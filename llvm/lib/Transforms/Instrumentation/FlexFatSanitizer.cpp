//===- FlexFatSanitizer.cpp - FlexFat Pointer Bounds Checking
//---------------===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//

#include "llvm/Transforms/Instrumentation/FlexFatSanitizer.h"
#include "llvm/ADT/DenseMap.h"
#include "llvm/ADT/MapVector.h"
#include "llvm/ADT/PostOrderIterator.h"
#include "llvm/ADT/SmallPtrSet.h"
#include "llvm/ADT/Statistic.h"
#include "llvm/ADT/StringSwitch.h"
#include "llvm/Analysis/CFG.h"
#include "llvm/Analysis/LoopInfo.h"
#include "llvm/Analysis/LoopIterator.h"
#include "llvm/Analysis/MemoryBuiltins.h"
#include "llvm/Analysis/ScalarEvolution.h"
#include "llvm/Analysis/ScalarEvolutionExpressions.h"
#include "llvm/Analysis/TargetLibraryInfo.h"
#include "llvm/Analysis/ValueTracking.h"
#include "llvm/Analysis/VectorUtils.h"
#include "llvm/IR/DataLayout.h"
#include "llvm/IR/Dominators.h"
#include "llvm/IR/Function.h"
#include "llvm/IR/IRBuilder.h"
#include "llvm/IR/InstIterator.h"
#include "llvm/IR/Instructions.h"
#include "llvm/IR/IntrinsicInst.h"
#include "llvm/IR/Intrinsics.h"
#include "llvm/IR/MDBuilder.h"
#include "llvm/IR/Module.h"
#include "llvm/IR/PatternMatch.h"
#include "llvm/IR/Type.h"
#include "llvm/Support/Debug.h"
#include "llvm/Support/ErrorHandling.h"
#include "llvm/Support/ModRef.h"
#include "llvm/Transforms/Utils/BasicBlockUtils.h"
#include "llvm/Transforms/Utils/LoopUtils.h"
#include "llvm/Transforms/Utils/ModuleUtils.h"
#include "llvm/Transforms/Utils/ScalarEvolutionExpander.h"

#include <algorithm>
#include <optional>

#include "flexfat/flexfat_layout.h"

using namespace llvm;
using namespace llvm::PatternMatch;

#define DEBUG_TYPE "flexfat"

STATISTIC(NumLoopRangeChecks, "Number of range checks emitted before loops");
STATISTIC(NumLoopAccessesCovered,
          "Number of loop accesses covered by a range check");
STATISTIC(NumGroupChecks, "Number of range checks emitted for access groups");
STATISTIC(NumGroupAccessesCovered,
          "Number of accesses covered by an access group's range check");
STATISTIC(NumRangeTagChecks, "Number of tag checks emitted with a range check");
STATISTIC(NumTagAccessesCovered,
          "Number of accesses covered by a range check's tag check");
STATISTIC(NumTagAccessesBlocked,
          "Number of accesses in a range check that keep their tag check: "
          "the object may be freed in between");
STATISTIC(NumLoopRejectNested,
          "Number of loop accesses kept: loop is not innermost");
STATISTIC(NumLoopRejectShape,
          "Number of loop accesses kept: loop does not exit only at its latch");
STATISTIC(NumLoopRejectMayExit,
          "Number of loop accesses kept: an instruction may leave the loop");
STATISTIC(NumLoopRejectConditional,
          "Number of loop accesses kept: access is conditional");
STATISTIC(NumLoopRejectTripCount,
          "Number of loop accesses kept: unknown iteration count");
STATISTIC(NumLoopRejectInexact,
          "Number of loop accesses kept: iteration count may be too small");
STATISTIC(NumLoopRejectAddress,
          "Number of loop accesses kept: address is not linear");

namespace {

/// Largest distance, stride and access width used in range checks. It keeps
/// every constant well inside 64 bits.
constexpr uint64_t MaxRangeConstant = 1ULL << 20;

static bool shouldInstrumentFunction(const Function &F) {
  return !F.isDeclaration() && !F.empty() &&
         !F.getName().starts_with("__flexfat_") &&
         !F.hasFnAttribute(Attribute::DisableSanitizerInstrumentation) &&
         !F.hasFnAttribute("no-sanitize-flexfat");
}

template <typename Callable>
static bool invalidateTemporalAttributes(Callable &C) {
  AttributeList Before = C.getAttributes();
  C.setMemoryEffects(MemoryEffects::unknown());
  C.removeFnAttr(Attribute::Speculatable);
  C.removeFnAttr(Attribute::NoSync);
  C.removeFnAttr(Attribute::NoFree);
  return Before != C.getAttributes();
}

enum class CheckKind { Read, Write, Escape, StoreEscape };

enum class BaseKind {
  /// The companion base is an allocation result propagated through SSA.
  StaticKnown,
  /// The companion base must be recovered from the input pointer at run time.
  Dynamic,
  /// Stack, constant, and otherwise statically non-FlexFat pointers.
  NonFlexFat,
};

struct BoundsRecord {
  Value *CheckedPointer = nullptr;
  Value *CompanionBase = nullptr;
  BaseKind Kind = BaseKind::Dynamic;
  /// LowFat's approximate inclusive upper bound from CheckedPointer.  A
  /// missing value is Bounds::UNKNOWN_BOUND in the LLVM 4 implementation.
  std::optional<uint64_t> StaticUpperBound;
};

/// A pointer operand to check: a scalar access has AccessTy, a memory range has
/// Length, and an escape has neither.
struct CheckedOperand {
  Instruction *Inst;
  Value *Pointer;
  CheckKind Kind;
  Type *AccessTy = nullptr;
  Value *Length = nullptr;
};

/// The bytes that several accesses cover together, relative to the address of
/// the first access added.
struct AccessRange {
  int64_t Low = 0;                // Lowest access start.
  int64_t Last = 0;               // Start of the access that ends last.
  int64_t End = 0;                // End of the highest checked byte.
  CheckedOperand LowAccess = {};  // The access at Low.
  CheckedOperand LastAccess = {}; // The access at Last.

  void add(const CheckedOperand &Access, int64_t Start, int64_t Width) {
    if (!End || Start < Low) {
      Low = Start;
      LowAccess = Access;
    }
    if (Start + Width > End) {
      Last = Start;
      End = Start + Width;
      LastAccess = Access;
    }
  }
};

/// Accesses of one loop that step through one object together.
struct LoopRange {
  Value *Root;
  const SCEV *Start;
  APInt Step;
  AccessRange Bytes;
  SmallVector<CheckedOperand, 4> Members; // The first one executed is in front.
  int64_t FirstOffset = 0;                // Its distance from Start.
};

/// Accesses of one basic block that all execute once the first one is reached,
/// at constant distances from its address.
struct AccessGroup {
  struct Member {
    CheckedOperand Access;
    int64_t Offset;
    /// Instructions before the access that may end a lifetime.
    unsigned Blockers;
  };
  const SCEV *Start;
  SmallVector<Member, 4> Members;
};

/// The operands of one check for several accesses.
struct RangeCheck {
  Value *Root;
  Value *Offset; // Lowest access start, relative to Root.
  Value *Length; // Bytes from there to the end of the highest checked byte.
  Value *Last;   // Start of the access that ends last, relative to Root.
  Instruction *InsertBefore;
  CheckedOperand LowAccess;
  CheckedOperand LastAccess;
  SmallVector<CheckedOperand, 4> Members; // The first one executed is in front.
  // Address of the first access executed, relative to Root, if one tag check is
  // enough for all members. Otherwise each member keeps its own.
  Value *First = nullptr;
};

// Immutable address geometry only. A generation observation must never be
// stored here: it belongs to the individual covered memory access.
struct GeometryRecord {
  Value *Tagged = nullptr;
  Value *Raw = nullptr;
  Value *Index = nullptr; // Table modes only.
  Value *Shift = nullptr; // log2(Size) for POW2 TBI, zero for foreign pointers.
  Value *Size = nullptr;
  Value *Base = nullptr;
  Value *Managed = nullptr;
  Value *ValidSlot = nullptr;
  Value *Entry = nullptr;
  Instruction *PrepareBefore = nullptr;
};

/// Whether any value that Ptr is derived from satisfies Pred. Looks through
/// casts, GEPs, selects, PHIs and optionally freezes.
static bool anyPointerSource(Value *Ptr, function_ref<bool(Value *)> Pred,
                             bool ThroughFreeze = true) {
  SmallVector<Value *, 16> Worklist{Ptr};
  SmallPtrSet<Value *, 16> Seen;
  while (!Worklist.empty()) {
    Value *V = Worklist.pop_back_val();
    if (!Seen.insert(V).second)
      continue;
    if (auto *Select = dyn_cast<SelectInst>(V))
      Worklist.append({Select->getTrueValue(), Select->getFalseValue()});
    else if (auto *Phi = dyn_cast<PHINode>(V))
      append_range(Worklist, Phi->incoming_values());
    else if (isa<GEPOperator, BitCastOperator, AddrSpaceCastOperator>(V) ||
             (ThroughFreeze && isa<FreezeInst>(V)))
      Worklist.push_back(cast<User>(V)->getOperand(0));
    else if (Pred(V))
      return true;
  }
  return false;
}

static bool isDefinitelyNonFlexFat(Value *Ptr) {
  return !anyPointerSource(Ptr, [](Value *V) {
    return !isa<AllocaInst, Constant>(V);
  });
}

/// Whether Ptr is derived from a call that returns one of its arguments, or
/// from an annotation. Scalar evolution looks through such a call, but the slot
/// is recovered from its result.
static bool isDerivedFromReturnedArgument(Value *Ptr) {
  return anyPointerSource(Ptr, [](Value *V) {
    auto *CB = dyn_cast<CallBase>(V);
    return CB && (CB->getReturnedArgOperand() ||
                  CB->getIntrinsicID() == Intrinsic::ptr_annotation);
  });
}

/// Whether I may free an object, or synchronize with a thread that does. The
/// tag of an object cannot change without such an instruction.
static bool mayEndLifetime(const Instruction &I, const TargetLibraryInfo &TLI) {
  if (auto *CB = dyn_cast<CallBase>(&I)) {
    if (!isa<CallInst>(CB) || CB->isInlineAsm())
      return true;
    if (isa<AnyMemIntrinsic>(CB) || CB->doesNotAccessMemory())
      return false;
    if (CB->hasFnAttr(Attribute::NoSync))
      return !CB->onlyReadsMemory() && !CB->hasFnAttr(Attribute::NoFree);
    // A function that only reads can still wait for another thread. Library
    // functions do not, but are not marked nosync.
    LibFunc LF;
    return !CB->onlyReadsMemory() || !TLI.getLibFunc(*CB, LF);
  }
  if (auto *LI = dyn_cast<LoadInst>(&I))
    return isStrongerThanMonotonic(LI->getOrdering());
  if (auto *SI = dyn_cast<StoreInst>(&I))
    return isStrongerThanMonotonic(SI->getOrdering());
  if (auto *RMW = dyn_cast<AtomicRMWInst>(&I))
    return isStrongerThanMonotonic(RMW->getOrdering());
  if (auto *CmpXchg = dyn_cast<AtomicCmpXchgInst>(&I))
    return isStrongerThanMonotonic(CmpXchg->getMergedOrdering());
  return isa<FenceInst>(I);
}

enum class AllocationKind { None, Direct, Interior };

/// Classify Ptr as an allocation result. Aligned allocations may return an
/// interior pointer, so only the other families return the slot base itself.
static AllocationKind getAllocationKind(Value *Ptr) {
  auto *CB = dyn_cast<CallBase>(Ptr);
  auto *F = CB ? dyn_cast<Function>(CB->getCalledOperand()->stripPointerCasts())
               : nullptr;
  if (!F)
    return AllocationKind::None;
  return StringSwitch<AllocationKind>(F->getName())
      .Cases({"malloc", "calloc", "realloc", "strdup", "strndup", "_Znwm",
              "_Znam", "_ZnwmRKSt9nothrow_t", "_ZnamRKSt9nothrow_t", "_Znwj",
              "_Znaj", "_ZnwjRKSt9nothrow_t", "_ZnajRKSt9nothrow_t"},
             AllocationKind::Direct)
      .Cases({"aligned_alloc", "valloc", "memalign", "pvalloc",
              "_ZnwmSt11align_val_t", "_ZnamSt11align_val_t",
              "_ZnwmSt11align_val_tRKSt9nothrow_t",
              "_ZnamSt11align_val_tRKSt9nothrow_t", "_ZnwjSt11align_val_t",
              "_ZnajSt11align_val_t", "_ZnwjSt11align_val_tRKSt9nothrow_t",
              "_ZnajSt11align_val_tRKSt9nothrow_t"},
             AllocationKind::Interior)
      .Default(AllocationKind::None);
}

class FlexFatSanitizer {
public:
  FlexFatSanitizer(Module &M, const FlexFatSanitizerOptions &Options)
      : M(M), Options(Options), DL(M.getDataLayout()),
        TLII(M.getTargetTriple()), TLI(TLII),
        IntptrTy(DL.getIntPtrType(M.getContext())) {
    if (Options.hasTBI() &&
        (M.getTargetTriple().getArch() != Triple::aarch64 ||
         !M.getTargetTriple().isOSLinux() ||
         M.getTargetTriple().getEnvironment() == Triple::GNUILP32 ||
         !DL.isLittleEndian() || DL.getPointerSizeInBits() != 64))
      report_fatal_error("FlexFat TBI requires little-endian Linux AArch64 with 64-bit pointers");
  }

  bool run(ModuleAnalysisManager &MAM);

private:
  Module &M;
  const FlexFatSanitizerOptions &Options;
  const DataLayout &DL;
  TargetLibraryInfoImpl TLII;
  TargetLibraryInfo TLI;
  Type *IntptrTy;
  bool usesInSlotTags() const {
    return Options.TBI == FlexFatTBIMode::LastByte ||
           Options.TBI == FlexFatTBIMode::PriorByte;
  }
  DenseMap<Value *, BoundsRecord> Bounds;
  DenseMap<Value *, Value *> RecoveredBases;
  DenseMap<Value *, Value *> RecoveredBaseOrigins;
  DenseMap<Value *, GeometryRecord> Geometries;
  DenseMap<Value *, Value *> BaseSizes;
  DenseMap<Instruction *, Value *> AccessLengths;
  DenseMap<std::pair<Instruction *, Value *>, GeometryRecord> SpatialGeometry;
  GeometryRecord &getGeometry(IRBuilder<> &B, Value *Ptr);
  GeometryRecord emitGeometry(IRBuilder<> &B, Value *Ptr);
  void materializeTemporalGeometry(IRBuilder<> &B, GeometryRecord &G);
  GeometryRecord &getTemporalGeometry(Value *Ptr);
  // Set when bounds recovery or escape sanitization adds helper instructions,
  // even if no check follows.
  bool AddedHelperIR = false;

  FunctionCallee ReportOobFn = nullptr;

  FunctionCallee getReportOobFn();

  bool instrumentFunction(Function &F, FunctionAnalysisManager &FAM);
  void planLoopRanges(Function &F, FunctionAnalysisManager &FAM,
                      ArrayRef<CheckedOperand> Operands,
                      SmallVectorImpl<RangeCheck> &Ranges,
                      SmallPtrSetImpl<Instruction *> &Covered);
  SmallVector<AccessGroup, 0>
  planAccessGroups(Function &F, FunctionAnalysisManager &FAM,
                   ArrayRef<CheckedOperand> Operands);
  bool emitAccessGroupChecks(const AccessGroup &Group,
                             SmallPtrSetImpl<Instruction *> &Covered);
  void emitRangeCheck(const RangeCheck &Range);
  /// The width to check, or zero to check only the start address.
  uint64_t getCheckedSize(TypeSize AccessSize) const {
    return Options.CheckWholeAccess ? AccessSize.getFixedValue() : 0;
  }
  /// The bytes that a range check must cover for an access of this width.
  int64_t getCheckedBytes(TypeSize AccessSize) const {
    return std::max<uint64_t>(getCheckedSize(AccessSize), 1);
  }
  static bool isStaticallyInBounds(const BoundsRecord &PtrBounds,
                                   uint64_t FixedAccessSize, CheckKind Kind);
  void collectOperands(Instruction *I,
                       SmallVectorImpl<CheckedOperand> &Operands);
  bool instrumentTemporal(const CheckedOperand &Access);
  CallInst *emitTagCheck(IRBuilder<> &B, const GeometryRecord &G, Value *Tagged,
                         Value *Length, CheckKind Kind,
                         Instruction *InsertBefore);
  Value *rawPointer(IRBuilder<> &IRB, Value *Ptr, const Twine &Name = "") {
    if (auto It = Geometries.find(Ptr);
        It != Geometries.end() && It->second.Raw)
      return It->second.Raw;
    Value *Int = IRB.CreatePtrToInt(Ptr, IntptrTy, Name);
    return Options.hasTBI()
               ? IRB.CreateAnd(
                     Int, ConstantInt::get(IntptrTy, 0x00ffffffffffffffULL),
                     "flexfat.raw")
               : Int;
  }
  bool instrumentMemoryAccess(Instruction *I, Value *Ptr, Type *AccessTy,
                              CheckKind Kind);
  bool instrumentPointerEscape(Instruction *I, Value *Ptr, CheckKind Kind);
  // Check-only pointer and path predicate. Never change the program's store.
  DenseMap<Value *, std::pair<Value *, Value *>> StoreEscapeOperands;
  DenseMap<Value *, Value *> StoreEscapeBoundsSources;
  std::pair<Value *, Value *> getStoreEscapeOperands(Value *Ptr);
  bool instrumentPointerCheck(Instruction *I, Value *Ptr,
                              uint64_t FixedAccessSize, Value *DynAccessSize,
                              CheckKind Kind);
  BoundsRecord getBounds(Value *Ptr);
  /// Bounds of a select operand without emitting IR. CompanionBase is the
  /// unrecovered root.
  BoundsRecord analyzeSelectOperand(Value *Ptr);
  void advanceStaticBound(std::optional<uint64_t> &Bound, GEPOperator *GEP);
  Value *castBase(Value *Base, Type *Ty, Instruction *Def);
  std::optional<uint64_t> getAllocationUpperBound(Value *Ptr);
  Value *getRecoveredBase(Value *CompanionBase);
  Value *getSafeTableIndex(IRBuilder<> &IRB, Value *PtrInt);
  Value *getBaseSize(IRBuilder<> &B, Value *Base, Value *BaseInt);
  bool doesIntEscape(Value *V, SmallPtrSetImpl<Value *> &Seen) const;
  static bool isEscapeCheck(CheckKind Kind) {
    return Kind == CheckKind::Escape || Kind == CheckKind::StoreEscape;
  }
  bool shouldSkipInstruction(const Instruction *I) const;
  void markInstrumented(Instruction *I);
  void markNoSanitize(Instruction *I);
  MDNode *emptyMetadata() { return MDNode::get(M.getContext(), {}); }

  void emitOobCheck(IRBuilder<> &IRB, Value *PtrInt, Value *Base,
                    Value *AllocSize, uint64_t FixedAccessSize,
                    Value *DynAccessSize, Instruction *InsertBefore,
                    CheckKind Kind, const RangeCheck *Range = nullptr,
                    Value *LastPtrInt = nullptr);

#ifdef FLEXFAT_CUSTOM_CONFIG
  // Build the IR to compute (AllocSize, Base) using runtime table lookups when
  // the region index is only known at runtime.
  std::pair<Value *, Value *>
  emitDynamicSlotMagic(IRBuilder<> &IRB, Value *PtrInt, Value *RegionIndex);

#endif

  // Helper: GEP + load from a fixed absolute base at runtime index.
  Value *loadFromFixedTable(IRBuilder<> &IRB, uint64_t TableBase, Type *ElemTy,
                            Value *Idx) {
    LLVMContext &Ctx = M.getContext();
    Type *I64Ty = Type::getInt64Ty(Ctx);
    Value *BasePtr = IRB.CreateIntToPtr(ConstantInt::get(I64Ty, TableBase),
                                        PointerType::getUnqual(Ctx));
    Value *Idx64 = IRB.CreateZExtOrTrunc(Idx, I64Ty);
    Value *GEP = IRB.CreateInBoundsGEP(ElemTy, BasePtr, {Idx64});
    auto *Load = IRB.CreateLoad(ElemTy, GEP);
    if (Options.hasTBI())
      Load->setMetadata(LLVMContext::MD_invariant_load, emptyMetadata());
    return Load;
  }

  // Shared with the runtime and the size-class configuration generator.
  static constexpr uint64_t RegionBase = FLEXFAT_REGION_BASE;
  static constexpr uint64_t RegionSizeLog = FLEXFAT_REGION_SIZE_LOG;
  static constexpr uint64_t NumSizeClasses = FLEXFAT_NUM_SIZE_CLASSES;
  static constexpr uint64_t MinSizeLog = FLEXFAT_MIN_SIZE_LOG;
  static constexpr uint64_t kTablesBase = FLEXFAT_TABLES_BASE;
  static constexpr uint64_t kTablesOffset = FLEXFAT_TABLES_OFFSET;
#ifndef FLEXFAT_CUSTOM_CONFIG
  static constexpr uint64_t kTemporalShadowOffset = FLEXFAT_TEMPORAL_SHADOW_OFFSET;
#endif
  static constexpr uint64_t UserAddressLimit = FLEXFAT_USER_ADDRESS_LIMIT;
  static constexpr uint64_t MaxSlotSize = FLEXFAT_REGION_SIZE / 4;
  // The bytes to follow a longer walk for. They exceed every slot, and lead to
  // valid addresses from any slot in either direction.
  static constexpr uint64_t MaxWalk = RegionBase / 2;
  static_assert(MaxSlotSize < MaxWalk / 2);
  static constexpr uint64_t ManagedTableBegin = RegionBase >> RegionSizeLog;
};

FunctionCallee FlexFatSanitizer::getReportOobFn() {
  if (!ReportOobFn) {
    Type *VoidTy = Type::getVoidTy(M.getContext());
    Type *I32Ty = Type::getInt32Ty(M.getContext());
    ReportOobFn = M.getOrInsertFunction(
        "__flexfat_report_oob",
        FunctionType::get(VoidTy, {IntptrTy, IntptrTy, IntptrTy, I32Ty},
                          false));
    if (auto *F = dyn_cast<Function>(ReportOobFn.getCallee())) {
      F->addFnAttr(Attribute::NoReturn);
      // inaccessibleMemOnly: prevents the branch from being eliminated
      // as "dead" if the optimizer can't prove OOB is impossible.
      F->setMemoryEffects(MemoryEffects::inaccessibleMemOnly());
    }
  }
  return ReportOobFn;
}

#ifdef FLEXFAT_CUSTOM_CONFIG
std::pair<Value *, Value *>
FlexFatSanitizer::emitDynamicSlotMagic(IRBuilder<> &IRB, Value *PtrInt,
                                       Value *RegionIndex) {
  LLVMContext &Ctx = M.getContext();
  Type *I64Ty = Type::getInt64Ty(Ctx);
  Type *I128Ty = Type::getInt128Ty(Ctx);

  Value *AllocSize64 = loadFromFixedTable(IRB, kTablesBase,
                                          I64Ty, RegionIndex);

  Value *AllocSize = IRB.CreateZExtOrTrunc(AllocSize64, IntptrTy);

  // In custom-config mode we deliberately use the reciprocal-multiply path
  // for every class, including power-of-two sizes, so runtime and
  // instrumentation recover bases the same way.
  Value *Magic64 = loadFromFixedTable(IRB, kTablesBase + kTablesOffset,
                                      I64Ty, RegionIndex);

  Value *Ptr128 = IRB.CreateZExt(PtrInt, I128Ty);
  Value *Magic128 =
      IRB.CreateZExt(IRB.CreateZExtOrTrunc(Magic64, IntptrTy), I128Ty);
  Value *Mul128 = IRB.CreateMul(Ptr128, Magic128);
  Value *Idx128 = IRB.CreateLShr(Mul128, ConstantInt::get(I128Ty, 64));
  Value *Idx = IRB.CreateTrunc(Idx128, IntptrTy);
  // Supported addresses are below 2^48 and sizes are at most region_size / 4.
  // The at-most-one-high quotient therefore has a non-overflowing product.
  Value *Candidate = IRB.CreateMul(Idx, AllocSize, "flexfat.base.candidate");
  Value *QuotientTooHigh =
      IRB.CreateICmpUGT(Candidate, PtrInt, "flexfat.quotient.high");
  Value *Slot = IRB.CreateSub(Idx, IRB.CreateZExt(QuotientTooHigh, IntptrTy),
                              "flexfat.slot");
  return {AllocSize, Slot};
}

#endif // FLEXFAT_CUSTOM_CONFIG

void FlexFatSanitizer::emitOobCheck(
    IRBuilder<> &IRB, Value *PtrInt, Value *Base, Value *AllocSize,
    uint64_t FixedAccessSize, Value *DynAccessSize, Instruction *InsertBefore,
    CheckKind Kind, const RangeCheck *Range, Value *LastPtrInt) {
  // The allocator reserves a trailing byte in every mode. Keep it available
  // for legal one-past escapes, but exclude it from memory accesses.
  Value *AccessBound = !isEscapeCheck(Kind)
                           ? IRB.CreateSub(AllocSize, IRB.getInt64(1))
                           : AllocSize;
  Value *Diff = IRB.CreateSub(PtrInt, Base);
  Value *IsOOB = nullptr;
  if (!FixedAccessSize && !DynAccessSize) {
    // The allocator reserves a trailing byte, so legal requested-object
    // one-past pointers remain strictly inside the slot. Reject slot-boundary
    // escapes before storing/reloading them can recover a neighbouring base.
    IsOOB = IRB.CreateICmpUGE(Diff, AccessBound);
    // Without TBI, the address -1 equals the unlimited size of foreign memory.
    if (isEscapeCheck(Kind) && !Options.hasTBI())
      IsOOB = IRB.CreateAnd(
          IsOOB, IRB.CreateICmpNE(AllocSize, IRB.getInt64(-1)));
  } else {
    Value *AccessSize = DynAccessSize;
    if (!AccessSize)
      AccessSize = ConstantInt::get(IntptrTy, FixedAccessSize);
    Value *TooWide = IRB.CreateICmpUGT(AccessSize, AccessBound);
    Value *Limit = IRB.CreateSub(AccessBound, AccessSize);
    Value *PastEnd = IRB.CreateICmpUGT(Diff, Limit);
    IsOOB = IRB.CreateOr(TooWide, PastEnd);
  }

  // Foreign memory has no bounds, but a range around the null pointer wraps and
  // fails the check. Test for that only after a failure: the weights keep both
  // conditions from being merged into the hot path.
  Instruction *OobTerm = SplitBlockAndInsertIfThen(
      IsOOB, InsertBefore, /*Unreachable=*/!Range,
      Range ? MDBuilder(M.getContext()).createUnlikelyBranchWeights()
            : nullptr);
  markNoSanitize(OobTerm);
  auto Report = [&](Instruction *Before, Value *Pointer, Value *IsWrite,
                    DebugLoc Loc) {
    IRBuilder<> B(Before);
    B.SetCurrentDebugLocation(Loc);
    B.SetNoSanitizeMetadata();
    return B.CreateCall(getReportOobFn(),
                        {Pointer, Base, AccessBound, IsWrite});
  };
  auto IsWrite = [&](CheckKind K) {
    return IRB.getInt32(K == CheckKind::Write);
  };
  if (!Range) {
    Report(OobTerm, PtrInt, IsWrite(Kind), IRB.getCurrentDebugLocation());
    return;
  }

  IRBuilder<> B(OobTerm);
  B.SetNoSanitizeMetadata();
  OobTerm = SplitBlockAndInsertIfThen(
      B.CreateICmpNE(AllocSize, ConstantInt::getSigned(IntptrTy, -1)), OobTerm,
      /*Unreachable=*/true);
  markNoSanitize(OobTerm);
  // A range can start in bounds. The access that ends last is then out of
  // bounds itself. Report the one or the other, from where it is.
  B.SetInsertPoint(OobTerm);
  Value *LowIsOOB = B.CreateICmpUGE(Diff, AccessBound);
  Value *LowIsWrite = IsWrite(Range->LowAccess.Kind);
  Value *LastIsWrite = IsWrite(Range->LastAccess.Kind);
  DebugLoc LowLoc = Range->LowAccess.Inst->getDebugLoc();
  DebugLoc LastLoc = Range->LastAccess.Inst->getDebugLoc();
  // Merged calls would lose their locations.
  if (LowLoc == LastLoc) {
    Value *Pointer = B.CreateSelect(LowIsOOB, PtrInt, LastPtrInt);
    if (LowIsWrite != LastIsWrite)
      LowIsWrite = B.CreateSelect(LowIsOOB, LowIsWrite, LastIsWrite);
    Report(OobTerm, Pointer, LowIsWrite, LowLoc)->setCannotMerge();
    return;
  }
  Instruction *LowTerm =
      SplitBlockAndInsertIfThen(LowIsOOB, OobTerm, /*Unreachable=*/true);
  markNoSanitize(LowTerm);
  Report(LowTerm, PtrInt, LowIsWrite, LowLoc)->setCannotMerge();
  Report(OobTerm, LastPtrInt, LastIsWrite, LastLoc)->setCannotMerge();
}

bool FlexFatSanitizer::shouldSkipInstruction(const Instruction *I) const {
  return I->hasMetadata(LLVMContext::MD_nosanitize) ||
         I->getMetadata("flexfat.instrumented");
}

void FlexFatSanitizer::markInstrumented(Instruction *I) {
  I->setMetadata("flexfat.instrumented", emptyMetadata());
}

void FlexFatSanitizer::markNoSanitize(Instruction *I) {
  I->setMetadata(LLVMContext::MD_nosanitize, emptyMetadata());
}

Value *FlexFatSanitizer::getRecoveredBase(Value *CompanionBase) {
  if (auto It = RecoveredBases.find(CompanionBase); It != RecoveredBases.end())
    return It->second;

  // A musttail result may only be followed by its return.  Recovery would be
  // dead for that zero-width return escape, and inserting it after the call
  // would invalidate the required musttail/ret pair.
  if (auto *Call = dyn_cast<CallInst>(CompanionBase);
      Call && Call->isMustTailCall()) {
    RecoveredBases[CompanionBase] = CompanionBase;
    return CompanionBase;
  }

  Function *F = nullptr;
  if (auto *I = dyn_cast<Instruction>(CompanionBase))
    F = I->getFunction();
  else if (auto *Arg = dyn_cast<Argument>(CompanionBase))
    F = Arg->getParent();
  assert(F && "dynamic FlexFat roots must belong to a function");

  Instruction *InsertBefore = nullptr;
  if (auto *Invoke = dyn_cast<InvokeInst>(CompanionBase)) {
    BasicBlock *NormalEdge =
        SplitEdge(Invoke->getParent(), Invoke->getNormalDest());
    assert(NormalEdge && "failed to split an invoke normal edge");
    InsertBefore = NormalEdge->getTerminator();
  } else if (isa<Argument>(CompanionBase)) {
    InsertBefore = &*F->getEntryBlock().getFirstInsertionPt();
  } else if (auto *Phi = dyn_cast<PHINode>(CompanionBase)) {
    // Skip a landingpad as well as the PHIs. Only TBI recovers a base from a
    // PHI, and its Linux targets never place one in a catchswitch block.
    BasicBlock *BB = Phi->getParent();
    BasicBlock::iterator InsertPt = BB->getFirstInsertionPt();
    assert(InsertPt != BB->end() && "PHI block must have an insertion point");
    InsertBefore = &*InsertPt;
  } else if (auto *I = dyn_cast<Instruction>(CompanionBase)) {
    InsertBefore = I->getNextNode();
    assert(InsertBefore &&
           "pointer root must have a following insertion point");
  }

  IRBuilder<> IRB(InsertBefore);
  IRB.SetNoSanitizeMetadata();
  GeometryRecord &G = getGeometry(IRB, CompanionBase);
  Value *Base =
      IRB.CreateIntToPtr(G.Base, CompanionBase->getType(), "flexfat.base");
  RecoveredBases[CompanionBase] = Base;
  RecoveredBaseOrigins[Base] = CompanionBase;
  BaseSizes[Base] = G.Size;
  AddedHelperIR = true;
  return Base;
}

GeometryRecord &FlexFatSanitizer::getGeometry(IRBuilder<> &B, Value *Ptr) {
  auto &G = Geometries[Ptr];
  if (G.Raw)
    return G;
  G = emitGeometry(B, Ptr);
  G.PrepareBefore = &*B.GetInsertPoint();
  return G;
}

GeometryRecord &FlexFatSanitizer::getTemporalGeometry(Value *Ptr) {
  (void)getRecoveredBase(Ptr);
  auto &G = Geometries.find(Ptr)->second;
  if (!G.Entry) {
    IRBuilder<> B(G.PrepareBefore);
    B.SetNoSanitizeMetadata();
    materializeTemporalGeometry(B, G);
  }
  return G;
}

GeometryRecord FlexFatSanitizer::emitGeometry(IRBuilder<> &B, Value *Ptr) {
  GeometryRecord G;
  G.Tagged = B.CreatePtrToInt(Ptr, IntptrTy, "flexfat.root.int");
  G.Raw = Options.hasTBI()
              ? B.CreateAnd(G.Tagged, B.getInt64(0x00ffffffffffffffULL),
                            "flexfat.raw")
              : G.Tagged;
#ifdef FLEXFAT_CUSTOM_CONFIG
  G.Index = getSafeTableIndex(B, G.Raw);
  auto [Size, Slot] = emitDynamicSlotMagic(B, G.Raw, G.Index);
  G.Size = Size;
  G.Base = B.CreateMul(Slot, Size, "flexfat.base.int");
#else
  if (Options.hasTBI()) {
    // Pow2 classes have size 2^(class+4). Derive immutable geometry from the
    // region instead of reading the size and mask tables on each root.
    Value *Region =
        B.CreateLShr(G.Raw, B.getInt64(RegionSizeLog), "flexfat.region.raw");
    Value *Class =
        B.CreateSub(Region, B.getInt64(ManagedTableBegin), "flexfat.class");
    G.Managed =
        B.CreateICmpULT(Class, B.getInt64(NumSizeClasses), "flexfat.managed");
    G.Shift = B.CreateSelect(G.Managed,
                             B.CreateAdd(Class, B.getInt64(MinSizeLog)),
                             B.getInt64(0), "flexfat.size.shift");
    Value *ManagedSize =
        B.CreateShl(B.getInt64(1), G.Shift, "flexfat.managed.size");
    G.Size =
        B.CreateSelect(G.Managed, ManagedSize, B.getInt64(-1), "flexfat.size");
    Value *Mask = B.CreateSelect(G.Managed, B.CreateNeg(ManagedSize),
                                 B.getInt64(0), "flexfat.mask");
    G.Base = B.CreateAnd(G.Raw, Mask, "flexfat.base.int");
  } else {
    G.Index = getSafeTableIndex(B, G.Raw);
    G.Size = B.CreateZExtOrTrunc(
        loadFromFixedTable(B, kTablesBase, B.getInt64Ty(), G.Index), IntptrTy);
    Value *Mask = B.CreateZExtOrTrunc(
        loadFromFixedTable(B, kTablesBase + 3 * kTablesOffset, B.getInt64Ty(),
                           G.Index),
        IntptrTy);
    Mask->setName("flexfat.mask");
    G.Base = B.CreateAnd(G.Raw, Mask, "flexfat.base.int");
  }
#endif
  return G;
}

// Temporal-only fields are requested lazily. Escape-only spatial preparation
// does not introduce temporal classification or shadow-address calculation.
void FlexFatSanitizer::materializeTemporalGeometry(IRBuilder<> &B,
                                                   GeometryRecord &G) {
  if (G.Entry)
    return;
  if (!G.Managed)
    G.Managed = B.CreateICmpNE(G.Size, ConstantInt::getSigned(IntptrTy, -1),
                               "flexfat.managed");
  if (usesInSlotTags()) {
    Value *Valid = G.Managed;
#ifdef FLEXFAT_CUSTOM_CONFIG
    Value *Start = B.CreateShl(G.Index, B.getInt64(RegionSizeLog));
    Value *End = B.CreateAdd(Start, B.getInt64(1ULL << RegionSizeLog));
    Valid = B.CreateAnd(Valid, B.CreateICmpUGE(G.Base, Start));
    Valid =
        B.CreateAnd(Valid, B.CreateICmpULE(G.Base, B.CreateSub(End, G.Size)));
    // Foreign pointers use the sentinel, but a partial managed slot must fail
    // even when its pointer tag matches that sentinel's valid zero generation.
    G.ValidSlot = B.CreateOr(B.CreateNot(G.Managed), Valid,
                             "flexfat.slot.valid");
#endif
    Value *Address =
        Options.TBI == FlexFatTBIMode::PriorByte
            ? B.CreateSub(G.Base, B.getInt64(1), "flexfat.metadata.address")
            : B.CreateAdd(G.Base, B.CreateSub(G.Size, B.getInt64(1)),
                          "flexfat.metadata.address");
    Value *Sentinel = B.CreatePtrToInt(
        M.getOrInsertGlobal("__flexfat_tbi_zero_sentinel", B.getInt8Ty()),
        IntptrTy);
    G.Entry = B.CreateIntToPtr(B.CreateSelect(Valid, Address, Sentinel),
                               B.getPtrTy(), "flexfat.metadata");
    return;
  }
#ifdef FLEXFAT_CUSTOM_CONFIG
  llvm_unreachable("Custom FlexFat TBI requires in-slot storage");
#else
  Value *Address;
  if (Options.TBI == FlexFatTBIMode::PackedShadow) {
    // One byte per slot, concatenating the POW2 classes below the anchor.
    // For slot shift s, prefix = 2^29 - (2^33 >> s). Combining that prefix
    // with the within-region slot index gives a single signed shift.
    Value *Within = B.CreateAnd(G.Raw, B.getInt64(0xffffffffULL));
    Value *Biased = B.CreateSub(Within, B.getInt64(1ULL << 33));
    Value *Offset = B.CreateAShr(Biased, G.Shift);
    // Foreign shifts are zero, which avoids poison. Select the zero
    // sentinel at the anchor. Keep the anchor outside the select so the
    // offset can feed a register-offset byte load. An integer add is folded
    // into the select by InstCombine, preventing this addressing mode when
    // spatial and temporal checks end up in separate blocks. This GEP is
    // deliberately not inbounds: the negative offset wraps to the packed
    // mapping below the anchor.
    Value *SafeOffset = B.CreateSelect(G.Managed, Offset, B.getInt64(0));
    Value *Anchor = B.CreateIntToPtr(B.getInt64(kTemporalShadowOffset),
                                    B.getPtrTy());
    G.Entry = B.CreateGEP(B.getInt8Ty(), Anchor, SafeOffset,
                          "flexfat.metadata");
    return;
  } else {
    Address = B.CreateAdd(B.CreateLShr(G.Base, B.getInt64(MinSizeLog)),
                          B.getInt64(kTemporalShadowOffset),
                          "flexfat.metadata.address");
  }
  G.Entry = B.CreateIntToPtr(Address, B.getPtrTy(), "flexfat.metadata");
#endif
}

// The slot size for a companion base. Direct allocation results have no
// recovery site to record one, so load it where it is needed.
Value *FlexFatSanitizer::getBaseSize(IRBuilder<> &B, Value *Base,
                                     Value *BaseInt) {
  if (Value *Size = BaseSizes.lookup(Base))
    return Size;
  if (auto G = Geometries.find(Base); G != Geometries.end())
    return G->second.Size;
  return B.CreateZExtOrTrunc(
      loadFromFixedTable(B, kTablesBase, B.getInt64Ty(),
                         getSafeTableIndex(B, BaseInt)),
      IntptrTy);
}

Value *FlexFatSanitizer::getSafeTableIndex(IRBuilder<> &IRB, Value *PtrInt) {
  Value *RawIndex = IRB.CreateLShr(
      PtrInt, ConstantInt::get(IntptrTy, RegionSizeLog), "flexfat.region.raw");
  Value *InUserAddressSpace =
      IRB.CreateICmpULT(PtrInt, ConstantInt::get(IntptrTy, UserAddressLimit),
                        "flexfat.address.valid");
  return IRB.CreateSelect(InUserAddressSpace, RawIndex,
                          ConstantInt::get(IntptrTy, 0), "flexfat.region");
}

std::optional<uint64_t> FlexFatSanitizer::getAllocationUpperBound(Value *Ptr) {
  uint64_t ObjectSize = 0;
  std::optional<uint64_t> StaticUpperBound = 0;
  if (getObjectSize(Ptr, ObjectSize, DL, &TLI))
    return ObjectSize;

  auto *CB = dyn_cast<CallBase>(Ptr);
  if (!CB)
    return StaticUpperBound;
  const auto *F =
      dyn_cast<Function>(CB->getCalledOperand()->stripPointerCasts());
  StringRef Name = F ? F->getName() : StringRef();
  unsigned SizeArg = 0;
  if (Name == "realloc" || Name == "aligned_alloc" || Name == "memalign")
    SizeArg = 1;
  if (Name == "calloc" && CB->arg_size() >= 2) {
    auto *Count = dyn_cast<ConstantInt>(CB->getArgOperand(0));
    auto *Size = dyn_cast<ConstantInt>(CB->getArgOperand(1));
    bool Overflow = false;
    if (Count && Size) {
      APInt Product = Count->getValue().umul_ov(Size->getValue(), Overflow);
      if (!Overflow && Product.getActiveBits() <= 64)
        StaticUpperBound = Product.getZExtValue();
    }
  } else if (SizeArg < CB->arg_size()) {
    if (auto *Size = dyn_cast<ConstantInt>(CB->getArgOperand(SizeArg));
        Size && Size->getValue().getActiveBits() <= 64)
      StaticUpperBound = Size->getZExtValue();
  }
  return StaticUpperBound;
}

void FlexFatSanitizer::advanceStaticBound(std::optional<uint64_t> &Bound,
                                          GEPOperator *GEP) {
  if (!Bound)
    return;
  APInt Offset(DL.getIndexTypeSizeInBits(GEP->getType()), 0);
  if (GEP->accumulateConstantOffset(DL, Offset) && Offset.isNonNegative() &&
      Offset.getActiveBits() <= 64 && Offset.getZExtValue() <= *Bound)
    *Bound -= Offset.getZExtValue();
  else
    Bound.reset();
}

Value *FlexFatSanitizer::castBase(Value *Base, Type *Ty, Instruction *Def) {
  IRBuilder<> IRB(Def->getNextNode());
  IRB.SetNoSanitizeMetadata();
  Value *Cast = IRB.CreateAddrSpaceCast(Base, Ty, "flexfat.base.cast");
  if (Value *Size = BaseSizes.lookup(Base))
    BaseSizes[Cast] = Size;
  AddedHelperIR |= isa<Instruction>(Cast);
  return Cast;
}

BoundsRecord FlexFatSanitizer::analyzeSelectOperand(Value *Ptr) {
  if (isDefinitelyNonFlexFat(Ptr))
    return {Ptr, nullptr, BaseKind::NonFlexFat, UINT64_MAX};

  if (auto *GEP = dyn_cast<GEPOperator>(Ptr)) {
    BoundsRecord Result = analyzeSelectOperand(GEP->getPointerOperand());
    advanceStaticBound(Result.StaticUpperBound, GEP);
    return Result;
  }
  if (isa<BitCastOperator, AddrSpaceCastOperator, FreezeInst>(Ptr))
    return analyzeSelectOperand(cast<User>(Ptr)->getOperand(0));
  if (getAllocationKind(Ptr) != AllocationKind::None)
    return {Ptr, Ptr, BaseKind::StaticKnown, getAllocationUpperBound(Ptr)};
  return {Ptr, Ptr, BaseKind::Dynamic, 0};
}

BoundsRecord FlexFatSanitizer::getBounds(Value *Ptr) {
  if (auto It = Bounds.find(Ptr); It != Bounds.end())
    return It->second;

  // Sanitizing an undefined path must not recover a fresh allocation base
  // from an already-offset pointer. Resolve lazily, after the parallel PHI
  // graph is complete, and retain the derived pointer's source bounds.
  if (auto It = StoreEscapeBoundsSources.find(Ptr);
      It != StoreEscapeBoundsSources.end()) {
    BoundsRecord Result = getBounds(It->second);
    Result.CheckedPointer = Ptr;
    Bounds[Ptr] = Result;
    return Result;
  }

  auto makeRecord = [Ptr](Value *Base, BaseKind Kind,
                          std::optional<uint64_t> StaticUpperBound = 0) {
    return BoundsRecord{Ptr, Base, Kind, StaticUpperBound};
  };
  if (isDefinitelyNonFlexFat(Ptr))
    return Bounds[Ptr] = makeRecord(
               ConstantPointerNull::get(cast<PointerType>(Ptr->getType())),
               BaseKind::NonFlexFat, UINT64_MAX);

  BoundsRecord Result;
  if (AllocationKind Kind = getAllocationKind(Ptr);
      Kind != AllocationKind::None) {
    Value *Base = Kind == AllocationKind::Direct ? Ptr : getRecoveredBase(Ptr);
    Result =
        makeRecord(Base, BaseKind::StaticKnown, getAllocationUpperBound(Ptr));
  } else if (auto *GEP = dyn_cast<GEPOperator>(Ptr)) {
    Result = getBounds(GEP->getPointerOperand());
    Result.CheckedPointer = Ptr;
    advanceStaticBound(Result.StaticUpperBound, GEP);
  } else if (isa<BitCastOperator, FreezeInst>(Ptr)) {
    Result = getBounds(cast<User>(Ptr)->getOperand(0));
    Result.CheckedPointer = Ptr;
  } else if (auto *Cast = dyn_cast<AddrSpaceCastInst>(Ptr)) {
    Result = getBounds(Cast->getOperand(0));
    Result.CheckedPointer = Ptr;
    Result.CompanionBase =
        castBase(Result.CompanionBase, Cast->getType(), Cast);
  } else if (auto *Select = dyn_cast<SelectInst>(Ptr)) {
    BoundsRecord TrueInfo = analyzeSelectOperand(Select->getTrueValue());
    BoundsRecord FalseInfo = analyzeSelectOperand(Select->getFalseValue());
    std::optional<uint64_t> StaticUpperBound =
        TrueInfo.StaticUpperBound && FalseInfo.StaticUpperBound
            ? std::optional<uint64_t>(std::min(*TrueInfo.StaticUpperBound,
                                               *FalseInfo.StaticUpperBound))
            : std::nullopt;
    if (TrueInfo.CompanionBase &&
        TrueInfo.CompanionBase == FalseInfo.CompanionBase) {
      Value *Base = getBounds(TrueInfo.CompanionBase).CompanionBase;
      if (Base->getType() != Select->getType())
        Base = castBase(Base, Select->getType(), Select);
      Result = makeRecord(Base,
                          TrueInfo.Kind == FalseInfo.Kind ? TrueInfo.Kind
                                                          : BaseKind::Dynamic,
                          StaticUpperBound);
    } else {
      Result = makeRecord(getRecoveredBase(Select), BaseKind::Dynamic,
                          StaticUpperBound);
    }
  } else if (auto *Phi = dyn_cast<PHINode>(Ptr)) {
    BasicBlock::iterator InsertPt = Phi->getParent()->getFirstNonPHIIt();
    unsigned NumIncoming = Phi->getNumIncomingValues();
    bool UseSizePhi = !anyPointerSource(Phi, [](Value *V) {
      return getAllocationKind(V) == AllocationKind::Direct;
    });

    auto *BasePhi =
        PHINode::Create(Phi->getType(), NumIncoming, "flexfat.base", InsertPt);
    PHINode *SizePhi = UseSizePhi ? PHINode::Create(IntptrTy, NumIncoming,
                                                    "flexfat.size", InsertPt)
                                  : nullptr;
    markNoSanitize(BasePhi);
    if (SizePhi) {
      markNoSanitize(SizePhi);
      BaseSizes[BasePhi] = SizePhi;
    }
    AddedHelperIR = true;
    Result = makeRecord(BasePhi, BaseKind::Dynamic, std::nullopt);
    Bounds[Ptr] = Result;

    // Complete the companion PHI's predecessor list before recursively
    // resolving any incoming value.  Recovering an invoke result splits its
    // normal edge, and SplitEdge updates every PHI in the destination block.
    // A partially constructed BasePhi would not yet have the edge that LLVM
    // is trying to rewrite.
    for (unsigned I = 0; I != NumIncoming; ++I)
      BasePhi->addIncoming(PoisonValue::get(Phi->getType()),
                           Phi->getIncomingBlock(I));
    if (SizePhi)
      for (unsigned I = 0; I != NumIncoming; ++I)
        SizePhi->addIncoming(PoisonValue::get(IntptrTy),
                             Phi->getIncomingBlock(I));

    std::optional<uint64_t> StaticUpperBound = UINT64_MAX;
    DenseMap<BasicBlock *, unsigned> IncomingEdges;
    for (unsigned I = 0; I != NumIncoming; ++I) {
      BoundsRecord Incoming = getBounds(Phi->getIncomingValue(I));
      // Duplicate switch edges from one predecessor must carry identical PHI
      // values. In particular, do not emit a separate size load for each edge.
      auto [Edge, IsNew] =
          IncomingEdges.try_emplace(Phi->getIncomingBlock(I), I);
      if (!IsNew) {
        BasePhi->setIncomingValue(I, BasePhi->getIncomingValue(Edge->second));
        if (SizePhi)
          SizePhi->setIncomingValue(I, SizePhi->getIncomingValue(Edge->second));
      } else {
        BasePhi->setIncomingValue(I, Incoming.CompanionBase);
        if (SizePhi) {
          IRBuilder<> B(Phi->getIncomingBlock(I)->getTerminator());
          B.SetNoSanitizeMetadata();
          // Direct allocations disable SizePhi, so only null bases can lack a
          // recorded size here.
          SizePhi->setIncomingValue(
              I, getBaseSize(B, Incoming.CompanionBase, B.getInt64(0)));
        }
      }
      if (StaticUpperBound && Incoming.StaticUpperBound)
        *StaticUpperBound =
            std::min(*StaticUpperBound, *Incoming.StaticUpperBound);
      else
        StaticUpperBound.reset();
    }
    Result.StaticUpperBound = StaticUpperBound;
  } else {
    // Arguments, loads, inttoptr, aggregate extraction, and unknown call
    // results follow LowFat's input-pointer rule: recover the base from the
    // pointer itself rather than guessing its stored or calling provenance.
    Result = makeRecord(getRecoveredBase(Ptr), BaseKind::Dynamic, 0);
  }

  Bounds[Ptr] = Result;
  return Result;
}

bool FlexFatSanitizer::doesIntEscape(Value *V,
                                     SmallPtrSetImpl<Value *> &Seen) const {
  if (!Seen.insert(V).second)
    return false;
  for (User *U : V->users()) {
    if (isa<ReturnInst>(U) || isa<CallBase>(U) || isa<StoreInst>(U) ||
        isa<IntToPtrInst>(U))
      return true;
    if (isa<CmpInst>(U) || isa<BranchInst>(U) || isa<SwitchInst>(U))
      continue;
    if (doesIntEscape(U, Seen))
      return true;
  }
  return false;
}

bool FlexFatSanitizer::isStaticallyInBounds(const BoundsRecord &PtrBounds,
                                            uint64_t FixedAccessSize,
                                            CheckKind Kind) {
  if (!PtrBounds.StaticUpperBound)
    return false;
  // StaticUpperBound describes the requested object, not its allocation
  // slot. The reserved trailing byte makes its exact one-past escape valid.
  // Keep scalar point accesses at that offset dynamically checked and
  // preserve width-aware access elision.
  return isEscapeCheck(Kind) ? FixedAccessSize <= *PtrBounds.StaticUpperBound
                             : FixedAccessSize < *PtrBounds.StaticUpperBound;
}

bool FlexFatSanitizer::instrumentPointerCheck(Instruction *I, Value *Ptr,
                                              uint64_t FixedAccessSize,
                                              Value *DynAccessSize,
                                              CheckKind Kind) {
  BoundsRecord PtrBounds = getBounds(Ptr);
  if (PtrBounds.Kind == BaseKind::NonFlexFat)
    return false;
  markInstrumented(I);

  if (!DynAccessSize && isStaticallyInBounds(PtrBounds, FixedAccessSize, Kind))
    return false;

  IRBuilder<> IRB(I);
  IRB.SetNoSanitizeMetadata();
  Value *PtrInt = rawPointer(IRB, Ptr);
  Value *BasePtr = PtrBounds.CompanionBase;
  Value *BasePtrInt = rawPointer(IRB, BasePtr);
  Value *SizeInt = DynAccessSize ? AccessLengths.lookup(I) : nullptr;
  if (DynAccessSize && !SizeInt)
    SizeInt = IRB.CreateZExtOrTrunc(DynAccessSize, IntptrTy);

  Instruction *CheckInsertBefore = I;
  std::optional<IRBuilder<>> GuardedIRB;
  IRBuilder<> *CheckIRB = &IRB;
  if (SizeInt) {
    Value *NonZero = IRB.CreateICmpNE(SizeInt, ConstantInt::get(IntptrTy, 0));
    Instruction *ThenTerm =
        SplitBlockAndInsertIfThen(NonZero, I, /*Unreachable=*/false);
    markNoSanitize(ThenTerm);
    GuardedIRB.emplace(ThenTerm);
    GuardedIRB->SetNoSanitizeMetadata();
    CheckIRB = &*GuardedIRB;
    CheckInsertBefore = ThenTerm;
  }

  Value *AllocSize = getBaseSize(*CheckIRB, BasePtr, BasePtrInt);

  emitOobCheck(*CheckIRB, PtrInt, BasePtrInt, AllocSize, FixedAccessSize,
               SizeInt, CheckInsertBefore, Kind);
  return true;
}

bool FlexFatSanitizer::instrumentMemoryAccess(Instruction *I, Value *Ptr,
                                              Type *AccessTy, CheckKind Kind) {
  TypeSize AccessSize = DL.getTypeStoreSize(AccessTy);
  if (AccessSize.isScalable()) {
    if (getBounds(Ptr).Kind == BaseKind::NonFlexFat)
      return false;
    IRBuilder<> B(I);
    B.SetNoSanitizeMetadata();
    return instrumentPointerCheck(I, Ptr, 0,
                                  B.CreateTypeSize(IntptrTy, AccessSize), Kind);
  }
  return instrumentPointerCheck(I, Ptr, getCheckedSize(AccessSize), nullptr,
                                Kind);
}

std::pair<Value *, Value *>
FlexFatSanitizer::getStoreEscapeOperands(Value *Ptr) {
  if (auto It = StoreEscapeOperands.find(Ptr); It != StoreEscapeOperands.end())
    return It->second;
  LLVMContext &Ctx = Ptr->getContext();
  auto *True = ConstantInt::getTrue(Ctx);
  auto *False = ConstantInt::getFalse(Ctx);
  auto *Null = ConstantPointerNull::get(cast<PointerType>(Ptr->getType()));

  // Only follow explicit undefined origins. Loads, calls and freeze results
  // are ordinary pointers whose escape checks must remain enabled.
  if (!anyPointerSource(
          Ptr, [](Value *V) { return isa<UndefValue>(V); },
          /*ThroughFreeze=*/false))
    return {Ptr, True};
  if (isa<UndefValue>(Ptr))
    return {Null, False};
  AddedHelperIR = true;

  // A safe parallel pointer graph keeps speculative bounds recovery away
  // from undef/poison as well. Merely guarding the final comparison would not
  // prevent a poison-derived metadata-table load earlier in the function.
  if (auto *Phi = dyn_cast<PHINode>(Ptr)) {
    auto Insert = Phi->getParent()->getFirstNonPHIIt();
    auto *Defined =
        PHINode::Create(Type::getInt1Ty(Ctx), Phi->getNumIncomingValues(),
                        "flexfat.escape.defined", Insert);
    auto *Safe = PHINode::Create(Ptr->getType(), Phi->getNumIncomingValues(),
                                 "flexfat.escape.pointer", Insert);
    markNoSanitize(Defined);
    markNoSanitize(Safe);
    StoreEscapeOperands[Ptr] = {Safe, Defined};
    for (unsigned N = 0; N != Phi->getNumIncomingValues(); ++N) {
      Defined->addIncoming(False, Phi->getIncomingBlock(N));
      Safe->addIncoming(Null, Phi->getIncomingBlock(N));
    }
    for (unsigned N = 0; N != Phi->getNumIncomingValues(); ++N) {
      auto [Incoming, IsDefined] =
          getStoreEscapeOperands(Phi->getIncomingValue(N));
      Defined->setIncomingValue(N, IsDefined);
      Safe->setIncomingValue(N, Incoming);
    }
    return {Safe, Defined};
  }
  auto *Inst = cast<Instruction>(Ptr);
  IRBuilder<> B(Inst->getNextNode());
  B.SetNoSanitizeMetadata();
  Value *Safe;
  Value *Defined;
  if (auto *Select = dyn_cast<SelectInst>(Ptr)) {
    auto [T, TD] = getStoreEscapeOperands(Select->getTrueValue());
    auto [F, FD] = getStoreEscapeOperands(Select->getFalseValue());
    // Freeze only the check's condition: poison/undef must neither reach a
    // branch nor make speculative bounds recovery unsafe. Share the choice
    // so the check pointer and its definedness predicate select the same arm.
    Value *Condition =
        B.CreateFreeze(Select->getCondition(), "flexfat.escape.condition");
    Safe = B.CreateSelect(Condition, T, F, "flexfat.escape.pointer");
    Defined = B.CreateSelect(Condition, TD, FD, "flexfat.escape.defined");
  } else {
    auto [Operand, IsDefined] = getStoreEscapeOperands(Inst->getOperand(0));
    auto *Clone = Inst->clone();
    Clone->setOperand(0, Operand);
    // The substituted null pointer need not satisfy the original GEP's
    // inbounds/no-wrap promises on an undefined path.
    if (auto *GEP = dyn_cast<GetElementPtrInst>(Clone))
      GEP->setNoWrapFlags(GEPNoWrapFlags::none());
    B.Insert(Clone, "flexfat.escape.derived");
    markNoSanitize(Clone);
    Safe = B.CreateSelect(IsDefined, Clone, Null, "flexfat.escape.pointer");
    // Constant predicates can fold this to Clone or Null; neither needs an
    // alias (and Null must never inherit a particular allocation's bounds).
    if (Safe != Clone && Safe != Null)
      StoreEscapeBoundsSources[Safe] = Clone;
    Defined = IsDefined;
  }
  StoreEscapeOperands[Ptr] = {Safe, Defined};
  return {Safe, Defined};
}

bool FlexFatSanitizer::instrumentPointerEscape(Instruction *I, Value *Ptr,
                                               CheckKind Kind) {
  if (auto *VT = dyn_cast<VectorType>(Ptr->getType())) {
    // Late instrumentation can see vectorized pointer-to-integer escapes.
    // Geometry and tags belong to individual pointers, never the vector.
    markInstrumented(I);
    IRBuilder<> B(I);
    B.SetNoSanitizeMetadata();
    DenseMap<std::pair<PHINode *, unsigned>, PHINode *> LanePhis;
    auto ScalarLane = [&](auto &&Self, Value *V, Value *Lane,
                          IRBuilder<> &Builder) -> Value * {
      if (!V->getType()->isVectorTy())
        return V;
      auto *Index = dyn_cast<ConstantInt>(Lane);
      if (Index)
        if (Value *Scalar = findScalarElement(V, Index->getZExtValue()))
          return Scalar;
      if (auto *GEP = dyn_cast<GEPOperator>(V)) {
        SmallVector<Value *, 4> Indices;
        for (Value *Offset : GEP->indices())
          Indices.push_back(Offset->getType()->isVectorTy()
                                ? Builder.CreateExtractElement(Offset, Lane)
                                : Offset);
        return Builder.CreateGEP(GEP->getSourceElementType(),
                                 Self(Self, GEP->getPointerOperand(), Lane,
                                      Builder),
                                 Indices, "flexfat.escape.pointer",
                                 GEP->getNoWrapFlags());
      }
      if (auto *Select = dyn_cast<SelectInst>(V)) {
        Value *Condition = Select->getCondition();
        if (Condition->getType()->isVectorTy())
          Condition = Builder.CreateExtractElement(Condition, Lane);
        return Builder.CreateSelect(
            Condition, Self(Self, Select->getTrueValue(), Lane, Builder),
            Self(Self, Select->getFalseValue(), Lane, Builder));
      }
      if (auto *Phi = dyn_cast<PHINode>(V)) {
        if (!Index)
          report_fatal_error("FlexFat cannot recover scalable pointer-PHI "
                             "escape provenance");
        auto Key = std::make_pair(Phi, unsigned(Index->getZExtValue()));
        if (auto It = LanePhis.find(Key); It != LanePhis.end())
          return It->second;
        auto *Scalar = PHINode::Create(
            VT->getElementType(), Phi->getNumIncomingValues(),
            "flexfat.escape.phi", Phi->getParent()->getFirstNonPHIIt());
        LanePhis[Key] = Scalar;
        markNoSanitize(Scalar);
        // Edge splitting must see complete predecessor lists, including cycles.
        for (unsigned N = 0; N < Phi->getNumIncomingValues(); ++N)
          Scalar->addIncoming(PoisonValue::get(Scalar->getType()),
                               Phi->getIncomingBlock(N));
        DenseMap<BasicBlock *, unsigned> IncomingEdges;
        for (unsigned N = 0; N < Phi->getNumIncomingValues(); ++N) {
          Value *Incoming = Phi->getIncomingValue(N);
          BasicBlock *Pred = Phi->getIncomingBlock(N);
          auto [Edge, IsNew] = IncomingEdges.try_emplace(Pred, N);
          if (!IsNew) {
            Scalar->setIncomingValue(N, Scalar->getIncomingValue(Edge->second));
            continue;
          }
          if (auto *Invoke = dyn_cast<InvokeInst>(Incoming))
            Pred = SplitEdge(Invoke->getParent(), Invoke->getNormalDest());
          IRBuilder<> IncomingBuilder(Pred->getTerminator());
          IncomingBuilder.SetNoSanitizeMetadata();
          Scalar->setIncomingValue(
              N, Self(Self, Incoming, Lane, IncomingBuilder));
        }
        return Scalar;
      }
      return Builder.CreateExtractElement(V, Lane, "flexfat.escape.lane");
    };
    if (auto *Fixed = dyn_cast<FixedVectorType>(VT)) {
      for (unsigned Lane = 0; Lane < Fixed->getNumElements(); ++Lane) {
        B.SetInsertPoint(I);
        Value *Element = ScalarLane(ScalarLane, Ptr, B.getInt64(Lane), B);
        instrumentPointerEscape(I, Element, Kind);
      }
      return true;
    }

    // Scalable vectors require one check for every runtime lane.
    Value *Count = B.CreateElementCount(IntptrTy, VT->getElementCount());
    BasicBlock *Entry = I->getParent();
    BasicBlock *Continue = Entry->splitBasicBlock(I->getIterator(),
                                                 "flexfat.escape.continue");
    BasicBlock *Loop = BasicBlock::Create(I->getContext(), "flexfat.escape.loop",
                                          I->getFunction(), Continue);
    Entry->getTerminator()->setSuccessor(0, Loop);
    markNoSanitize(Entry->getTerminator());
    B.SetInsertPoint(Loop);
    PHINode *Lane = B.CreatePHI(IntptrTy, 2, "flexfat.escape.index");
    Lane->addIncoming(ConstantInt::get(IntptrTy, 0), Entry);
    Value *Element = ScalarLane(ScalarLane, Ptr, Lane, B);
    Value *Next = B.CreateAdd(Lane, ConstantInt::get(IntptrTy, 1));
    BranchInst *Latch = B.CreateCondBr(B.CreateICmpULT(Next, Count), Loop,
                                      Continue);
    instrumentPointerEscape(Latch, Element, Kind);
    Lane->addIncoming(Next, Latch->getParent());
    return true;
  }
  Instruction *CheckBefore = I;
  if (Kind == CheckKind::StoreEscape) {
    // Retain the original store's marker even if its escape check is skipped
    // or inserted at a conditional block's terminator.
    markInstrumented(I);
    auto [Safe, Defined] = getStoreEscapeOperands(Ptr);
    if (auto *C = dyn_cast<ConstantInt>(Defined)) {
      if (C->isZero())
        return false;
    } else {
      // This block contains only the escape check. The original destination
      // check and store execute on both paths.
      CheckBefore = SplitBlockAndInsertIfThen(Defined, I, /*Unreachable=*/false);
      markNoSanitize(CheckBefore);
    }
    Ptr = Safe;
  }
  return instrumentPointerCheck(CheckBefore, Ptr, 0, nullptr, Kind);
}

/// List the operands of I to check, in check order.
void FlexFatSanitizer::collectOperands(
    Instruction *I, SmallVectorImpl<CheckedOperand> &Operands) {
  auto Access = [&](Value *Ptr, Type *Ty, CheckKind Kind) {
    Operands.push_back({I, Ptr, Kind, Ty});
  };
  auto Range = [&](Value *Ptr, Value *Length, CheckKind Kind) {
    if (auto *C = dyn_cast<ConstantInt>(Length); !C || !C->isZero())
      Operands.push_back({I, Ptr, Kind, nullptr, Length});
  };
  auto Escape = [&](Value *V, CheckKind Kind = CheckKind::Escape) {
    if (V && V->getType()->isPointerTy())
      Operands.push_back({I, V, Kind});
  };

  if (auto *LI = dyn_cast<LoadInst>(I))
    Access(LI->getPointerOperand(), LI->getType(), CheckKind::Read);
  else if (auto *SI = dyn_cast<StoreInst>(I)) {
    Access(SI->getPointerOperand(), SI->getValueOperand()->getType(),
           CheckKind::Write);
    Escape(SI->getValueOperand(), CheckKind::StoreEscape);
  } else if (auto *RMW = dyn_cast<AtomicRMWInst>(I))
    Access(RMW->getPointerOperand(), RMW->getValOperand()->getType(),
           CheckKind::Write);
  else if (auto *CmpXchg = dyn_cast<AtomicCmpXchgInst>(I))
    Access(CmpXchg->getPointerOperand(), CmpXchg->getNewValOperand()->getType(),
           CheckKind::Write);
  else if (auto *MS = dyn_cast<MemSetInst>(I))
    Range(MS->getDest(), MS->getLength(), CheckKind::Write);
  else if (auto *MT = dyn_cast<MemTransferInst>(I)) {
    Range(MT->getDest(), MT->getLength(), CheckKind::Write);
    Range(MT->getSource(), MT->getLength(), CheckKind::Read);
  } else if (auto *RI = dyn_cast<ReturnInst>(I))
    Escape(RI->getReturnValue());
  else if (auto *IV = dyn_cast<InsertValueInst>(I))
    Escape(IV->getInsertedValueOperand());
  else if (auto *IE = dyn_cast<InsertElementInst>(I))
    Escape(IE->getOperand(1));
  else if (auto *P2I = dyn_cast<PtrToIntInst>(I)) {
    // Vector operands are checked lane by lane.
    SmallPtrSet<Value *, 16> Seen;
    if (doesIntEscape(P2I, Seen))
      Operands.push_back({I, P2I->getPointerOperand(), CheckKind::Escape});
  } else if (auto *CB = dyn_cast<CallBase>(I);
             CB && !isa<IntrinsicInst>(CB) &&
             !(CB->getCalledFunction() &&
               CB->getCalledFunction()->doesNotAccessMemory())) {
    SmallPtrSet<Value *, 4> CheckedArgs;
    for (Value *Arg : CB->args())
      if (CheckedArgs.insert(Arg).second)
        Escape(Arg);
  }
}

// Emit an ordinary generation observation for an access, like HWASan. Range
// checks have already dealt with those that share one. Later optimization may
// reuse observations when no intervening operation can invalidate them.
bool FlexFatSanitizer::instrumentTemporal(const CheckedOperand &Access) {
  Instruction *I = Access.Inst;
  IRBuilder<> B(I);
  B.SetNoSanitizeMetadata();
  Instruction *CheckBefore = I;
  if (!isa<ConstantInt>(Access.Length)) {
    CheckBefore = SplitBlockAndInsertIfThen(
        B.CreateICmpNE(Access.Length, ConstantInt::get(IntptrTy, 0)), I, false);
    markNoSanitize(CheckBefore);
    B.SetInsertPoint(CheckBefore);
  }
  auto Spatial = SpatialGeometry.find({I, Access.Pointer});
  GeometryRecord G = Spatial != SpatialGeometry.end()
                         ? Spatial->second
                         : Geometries.find(Access.Pointer)->second;
  // A proven same-slot root shares geometry, never the actual pointer tag.
  if (Spatial != SpatialGeometry.end()) {
    auto *Tagged = dyn_cast<PtrToIntInst>(G.Tagged);
    if (!Tagged || Tagged->getPointerOperand() != Access.Pointer)
      G.Tagged = B.CreatePtrToInt(Access.Pointer, IntptrTy);
  }
  emitTagCheck(B, G, G.Tagged, Access.Length, Access.Kind, CheckBefore);
  I->setMetadata("flexfat.temporal", emptyMetadata());
  return true;
}

CallInst *FlexFatSanitizer::emitTagCheck(IRBuilder<> &B,
                                         const GeometryRecord &G, Value *Tagged,
                                         Value *Length, CheckKind Kind,
                                         Instruction *InsertBefore) {
  auto *Generation = B.CreateLoad(B.getInt8Ty(), G.Entry, "flexfat.generation");
  Generation->setAlignment(Align(1));
  Value *Tag = B.CreateTrunc(B.CreateLShr(Tagged, 56), B.getInt8Ty());
  Value *Matches = B.CreateICmpEQ(Tag, Generation);
  Value *Valid = G.ValidSlot ? B.CreateAnd(G.ValidSlot, Matches) : Matches;
  auto *Failure = SplitBlockAndInsertIfThen(
      B.CreateNot(Valid), InsertBefore, true,
      MDBuilder(M.getContext()).createBranchWeights(1, 1048575));
  markNoSanitize(Failure);
  // Keep geometry validation and tag equality in one temporal predicate.
  Failure->getParent()->getSinglePredecessor()->getTerminator()->setMetadata(
      LLVMContext::MD_unpredictable, emptyMetadata());
  // The insertion point may have the location of another instruction.
  DebugLoc Loc = B.getCurrentDebugLocation();
  B.SetInsertPoint(Failure);
  B.SetCurrentDebugLocation(Loc);
  auto Reporter = M.getOrInsertFunction(
      "__flexfat_report_temporal_v3",
      FunctionType::get(B.getVoidTy(),
                        {IntptrTy, IntptrTy, B.getInt32Ty(), B.getInt32Ty()},
                        false));
  if (auto *RF = dyn_cast<Function>(Reporter.getCallee())) {
    invalidateTemporalAttributes(*RF);
    RF->removeFnAttr(Attribute::WillReturn);
    RF->addFnAttr(Attribute::Cold);
    RF->addFnAttr(Attribute::NoReturn);
  }
  return B.CreateCall(Reporter,
                      {Tagged, Length, B.getInt32(Kind == CheckKind::Write),
                       B.CreateZExt(Generation, B.getInt32Ty())});
}

/// Whether V is X - (X % Step ? X % Step : Step), a multiple of the power of
/// two Step. A vectorized loop that must leave iterations to its remainder ends
/// there.
static bool isMultipleBelow(Value *V, const APInt &Step) {
  Value *X, *Rem;
  if (match(V,
            m_Sub(m_Value(X), m_Select(m_SpecificICmp(ICmpInst::ICMP_EQ,
                                                      m_Value(Rem), m_Zero()),
                                       m_SpecificInt(Step), m_Deferred(Rem)))))
    return match(Rem, m_And(m_Specific(X), m_SpecificInt(Step - 1)));
  // The combined form for a step of two.
  return Step == 2 && match(V, m_c_Add(m_Or(m_Value(X), m_SpecificInt(-Step)),
                                       m_Deferred(X)));
}

/// A lower bound on the computed iteration count of L in those cases in which
/// it is too small: all ones if it never is, zero if nothing is known.
///
/// Scalar evolution may assume that a loop ends and that its counter does not
/// wrap around, but a loop that breaks these assumptions leaves the object and
/// must be reported. Judge the count by the exit condition alone: the counter
/// has the values Start, Start + Step, ... modulo 2^BitWidth.
static uint64_t getCountIfTooSmall(ScalarEvolution &SE, const Loop *L,
                                   Value *Cond, bool ExitIfTrue) {
  // The smaller count of two conditions is used if either one ends the loop.
  Value *A, *B;
  if (ExitIfTrue ? match(Cond, m_LogicalOr(m_Value(A), m_Value(B)))
                 : match(Cond, m_LogicalAnd(m_Value(A), m_Value(B))))
    return std::min(getCountIfTooSmall(SE, L, A, ExitIfTrue),
                    getCountIfTooSmall(SE, L, B, ExitIfTrue));

  auto *Cmp = dyn_cast<ICmpInst>(Cond);
  if (!Cmp || !SE.isSCEVable(Cmp->getOperand(0)->getType()))
    return 0;
  CmpInst::Predicate Pred =
      ExitIfTrue ? Cmp->getInversePredicate() : Cmp->getPredicate();
  const SCEV *Counter = SE.getSCEV(Cmp->getOperand(0));
  Value *BoundValue = Cmp->getOperand(1);
  const SCEV *Bound = SE.getSCEV(BoundValue);
  if (SE.isLoopInvariant(Counter, L)) {
    std::swap(Counter, Bound);
    BoundValue = Cmp->getOperand(0);
    Pred = CmpInst::getSwappedPredicate(Pred);
  }
  auto *AR = dyn_cast<SCEVAddRecExpr>(Counter);
  if (!AR || AR->getLoop() != L || !AR->isAffine() ||
      !SE.isLoopInvariant(Bound, L))
    return 0;
  auto *StepC = dyn_cast<SCEVConstant>(AR->getStepRecurrence(SE));
  const SCEV *Start = AR->getStart();
  if (Start->getType()->isPointerTy()) {
    Start = SE.getLosslessPtrToIntExpr(Start);
    Bound = SE.getLosslessPtrToIntExpr(Bound);
  }
  if (!StepC || isa<SCEVCouldNotCompute>(Start) ||
      isa<SCEVCouldNotCompute>(Bound))
    return 0;
  APInt Step = StepC->getAPInt();
  bool Down = Step.isNegative();
  Step = Step.abs();

  if (Pred == CmpInst::ICMP_NE) {
    // The counter first meets the bound after Distance / Step iterations if
    // this is a whole number. Otherwise it steps over the bound.
    if (Step.isOne())
      return UINT64_MAX;
    const SCEV *Distance =
        Down ? SE.getMinusSCEV(Start, Bound) : SE.getMinusSCEV(Bound, Start);
    bool Meets;
    if (Step.isPowerOf2())
      Meets = SE.getMinTrailingZeros(Distance) >= Step.logBase2() ||
              (SE.getMinTrailingZeros(Start) >= Step.logBase2() &&
               isMultipleBelow(BoundValue, Step));
    else
      Meets = SE.getURemExpr(Distance, SE.getConstant(Step))->isZero();
    return Meets ? UINT64_MAX : 0;
  }
  // The counter must move towards the bound.
  if (Down ? !ICmpInst::isGT(Pred) && !ICmpInst::isGE(Pred)
           : !ICmpInst::isLT(Pred) && !ICmpInst::isLE(Pred))
    return 0;

  // Map the condition to an upward count with Counter < Limit, unsigned.
  auto RangeOf = [&](const SCEV *S) {
    S = SE.applyLoopGuards(S, L);
    ConstantRange R = CmpInst::isSigned(Pred)
                          ? SE.getSignedRange(S).sub(ConstantRange(
                                APInt::getSignedMinValue(Step.getBitWidth())))
                          : SE.getUnsignedRange(S);
    return Down ? R.binaryNot() : R;
  };
  APInt Limit = RangeOf(Bound).getUnsignedMax();
  if (CmpInst::isNonStrictPredicate(Pred)) {
    // Counter <= the largest value always holds.
    if (Limit.isMaxValue())
      return 0;
    ++Limit;
  }
  // The counter cannot wrap around before it is at least Limit.
  APInt LastSafe = APInt::getMaxValue(Step.getBitWidth()) - (Step - 1);
  if (Limit.ule(LastSafe))
    return UINT64_MAX;
  // It can only do so if the bound exceeds LastSafe, so the computed count is
  // at least the number of steps from Start to there. A Start close to the end
  // makes this zero. The count is rounded up by adding Step - 1 to the
  // distance, which must not overflow either.
  ConstantRange Starts = RangeOf(Start);
  if (Starts.getUnsignedMin().ult(Step - 1) ||
      Starts.getUnsignedMax().ugt(LastSafe))
    return 0;
  return (LastSafe - Starts.getUnsignedMax()).udiv(Step).getLimitedValue();
}

// Find loop accesses whose complete address range is known before the loop, and
// expand that range in the preheader. This runs before any check is inserted,
// while the loop analyses are still valid.
//
// A range is only used when every one of its accesses is certain to execute
// once the preheader is reached. Its lowest and highest addresses are then real
// accesses, and since a slot is contiguous, checking both is equivalent to
// checking each access: the range check reports an error exactly when one of
// the checks it replaces would have. This needs an iteration count that is
// exact, or one that is too small only when it already exceeds every slot.
void FlexFatSanitizer::planLoopRanges(Function &F, FunctionAnalysisManager &FAM,
                                      ArrayRef<CheckedOperand> Operands,
                                      SmallVectorImpl<RangeCheck> &Ranges,
                                      SmallPtrSetImpl<Instruction *> &Covered) {
  auto &LI = FAM.getResult<LoopAnalysis>(F);
  if (LI.empty())
    return;
  auto &DT = FAM.getResult<DominatorTreeAnalysis>(F);

  MapVector<Loop *, SmallVector<CheckedOperand, 8>> LoopAccesses;
  for (const CheckedOperand &Op : Operands)
    if (Op.AccessTy && !isDefinitelyNonFlexFat(Op.Pointer))
      if (Loop *L = LI.getLoopFor(Op.Inst->getParent()))
        LoopAccesses[L].push_back(Op);

  // Checks that need no scalar evolution, so that preheaders can be added
  // before it is computed.
  bool AddedPreheader = false;
  LoopAccesses.remove_if([&](auto &Entry) {
    auto &[L, Accesses] = Entry;
    if (!L->isInnermost()) {
      NumLoopRejectNested += Accesses.size();
      return true;
    }
    // The latch must be the only exit, so each iteration runs to its end.
    BasicBlock *Latch = L->getLoopLatch();
    LoopBlocksRPO RPO(L);
    RPO.perform(&LI);
    if (!Latch || L->getExitingBlock() != Latch ||
        containsIrreducibleCFG<const BasicBlock *>(RPO, LI)) {
      NumLoopRejectShape += Accesses.size();
      return true;
    }
    for (BasicBlock *BB : L->blocks())
      if (!isGuaranteedToTransferExecutionToSuccessor(BB)) {
        NumLoopRejectMayExit += Accesses.size();
        return true;
      }
    erase_if(Accesses, [&](const CheckedOperand &Op) {
      bool Conditional = !DT.dominates(Op.Inst->getParent(), Latch);
      NumLoopRejectConditional += Conditional;
      return Conditional;
    });
    if (Accesses.empty())
      return true;
    if (!L->getLoopPreheader()) {
      if (!InsertPreheaderForLoop(L, &DT, &LI, nullptr,
                                  /*PreserveLCSSA=*/false)) {
        NumLoopRejectShape += Accesses.size();
        return true;
      }
      AddedPreheader = true;
    }
    return false;
  });
  if (LoopAccesses.empty())
    return;

  auto &SE = FAM.getResult<ScalarEvolutionAnalysis>(F);
  if (AddedPreheader) {
    SE.forgetAllLoops();
    AddedHelperIR = true;
  }

  SCEVExpander Expander(SE, "flexfat.loop", /*PreserveLCSSA=*/false);
  for (auto &[L, Accesses] : LoopAccesses) {
    Instruction *InsertBefore = L->getLoopPreheader()->getTerminator();
    const SCEV *Backedges = SE.getBackedgeTakenCount(L);
    if (isa<SCEVCouldNotCompute>(Backedges) ||
        SE.getTypeSizeInBits(Backedges->getType()) > 64 ||
        !Expander.isSafeToExpandAt(Backedges, InsertBefore)) {
      NumLoopRejectTripCount += Accesses.size();
      continue;
    }

    auto *Branch = dyn_cast<BranchInst>(L->getLoopLatch()->getTerminator());
    uint64_t CountIfTooSmall =
        Branch && Branch->isConditional()
            ? getCountIfTooSmall(SE, L, Branch->getCondition(),
                                 !L->contains(Branch->getSuccessor(0)))
            : 0;

    // An access is followed by the whole loop before its next iteration.
    bool CheckTagOnce =
        Options.hasTBI() && none_of(L->blocks(), [&](const BasicBlock *BB) {
          return any_of(*BB, [&](const Instruction &I) {
            return mayEndLifetime(I, TLI);
          });
        });

    SmallVector<LoopRange, 4> Groups;
    for (const CheckedOperand &Op : Accesses) {
      TypeSize Size = DL.getTypeStoreSize(Op.AccessTy);
      const SCEV *Start = SE.getSCEV(Op.Pointer);
      APInt Step(64, 0);
      bool Linear = SE.getTypeSizeInBits(Start->getType()) == 64 &&
                    Op.Pointer->getType()->getPointerAddressSpace() == 0 &&
                    !Size.isScalable() &&
                    Size.getFixedValue() <= MaxRangeConstant &&
                    !(Options.hasTBI() && Size.isZero()); // Has no tag check.
      if (auto *AR = dyn_cast<SCEVAddRecExpr>(Start);
          Linear && AR && AR->getLoop() == L) {
        auto *StepC = dyn_cast<SCEVConstant>(AR->getStepRecurrence(SE));
        Linear = AR->isAffine() && StepC &&
                 StepC->getAPInt().abs().ule(MaxRangeConstant);
        if (Linear)
          Step = StepC->getAPInt();
        Start = AR->getStart();
      }
      auto *Root = dyn_cast<SCEVUnknown>(SE.getPointerBase(Start));
      // The root may be foreign memory, which passes every check, while the
      // slot of the access itself has been freed.
      if (Options.hasTBI() && isDerivedFromReturnedArgument(Op.Pointer))
        Linear = false;
      if (!Linear || !Root || !SE.isAvailableAtLoopEntry(Start, L) ||
          !Expander.isSafeToExpandAt(Start, InsertBefore)) {
        ++NumLoopRejectAddress;
        continue;
      }
      // An address that does not change needs no count. Any other access must
      // leave the largest slot before the count can be wrong.
      if (!Step.isZero() && CountIfTooSmall != UINT64_MAX &&
          SaturatingMultiply(CountIfTooSmall, Step.abs().getZExtValue()) <
              MaxSlotSize) {
        ++NumLoopRejectInexact;
        continue;
      }

      LoopRange *Group = nullptr;
      int64_t Delta = 0;
      for (LoopRange &G : Groups) {
        if (G.Root != Root->getValue() || G.Step != Step)
          continue;
        auto Difference = SE.computeConstantDifference(Start, G.Start);
        if (Difference && Difference->abs().ule(MaxRangeConstant)) {
          Group = &G;
          Delta = Difference->getSExtValue();
          break;
        }
      }
      if (!Group) {
        Groups.push_back({Root->getValue(), Start, Step, {}, {}});
        Group = &Groups.back();
      }
      Group->Bytes.add(Op, Delta, getCheckedBytes(Size));
      // Operands are in function order, which can differ. Members execute in
      // every iteration, so one of any two dominates the other.
      if (Group->Members.empty() ||
          DT.dominates(Op.Inst, Group->Members.front().Inst)) {
        Group->Members.insert(Group->Members.begin(), Op);
        Group->FirstOffset = Delta;
      } else {
        Group->Members.push_back(Op);
      }
    }
    if (Groups.empty())
      continue;

    IRBuilder<> B(InsertBefore);
    B.SetNoSanitizeMetadata();
    // The checks in the loop may not depend on the count, or not on all of it.
    // The branch to the report must be defined all the same.
    auto Freeze = [&](Value *V) {
      return isGuaranteedNotToBeUndefOrPoison(V, nullptr, InsertBefore, &DT)
                 ? V
                 : B.CreateFreeze(V);
    };
    Value *Count =
        B.CreateZExt(Freeze(Expander.expandCodeFor(
                         Backedges, Backedges->getType(), InsertBefore)),
                     IntptrTy);
    APInt MaxCount = SE.getUnsignedRangeMax(Backedges).zextOrTrunc(64);
    for (LoopRange &G : Groups) {
      auto Const = [&](int64_t V) {
        return ConstantInt::getSigned(IntptrTy, V);
      };
      Value *Offset = Freeze(Expander.expandCodeFor(
          SE.removePointerBase(G.Start), IntptrTy, InsertBefore));
      Value *First = CheckTagOnce ? B.CreateAdd(Offset, Const(G.FirstOffset),
                                                "flexfat.loop.first")
                                  : nullptr;
      // Bytes from the first iteration's address to the last iteration's. The
      // addresses of a long walk must not wrap around.
      uint64_t Stride = G.Step.abs().getZExtValue();
      Value *Steps = Count;
      if (Stride && MaxCount.ugt(MaxWalk / Stride))
        Steps = B.CreateBinaryIntrinsic(Intrinsic::umin, Count,
                                        Const(MaxWalk / Stride));
      Value *Travel = B.CreateMul(Steps, Const(Stride), "flexfat.loop.travel");
      if (G.Step.isNegative())
        Offset = B.CreateSub(Offset, Travel);
      Value *Low = B.CreateAdd(Offset, Const(G.Bytes.Low), "flexfat.loop.low");
      Value *Last = B.CreateAdd(B.CreateAdd(Offset, Travel),
                                Const(G.Bytes.Last), "flexfat.loop.last");
      Value *Length = B.CreateAdd(Travel, Const(G.Bytes.End - G.Bytes.Low),
                                  "flexfat.loop.length");
      Ranges.push_back({G.Root, Low, Length, Last, InsertBefore,
                        G.Bytes.LowAccess, G.Bytes.LastAccess, G.Members,
                        First});
      for (const CheckedOperand &Op : G.Members)
        Covered.insert(Op.Inst);
      ++NumLoopRangeChecks;
      NumLoopAccessesCovered += G.Members.size();
    }
    AddedHelperIR = true;
  }
  for (Instruction *I : Expander.getAllInsertedInstructions())
    markNoSanitize(I);
}

// Find accesses of one basic block whose addresses differ by constants. Like
// planLoopRanges, this needs analyses that are still valid.
//
// Every member is certain to execute once the first is reached, so one check
// before the first reports an error exactly when a member's own check would.
SmallVector<AccessGroup, 0>
FlexFatSanitizer::planAccessGroups(Function &F, FunctionAnalysisManager &FAM,
                                   ArrayRef<CheckedOperand> Operands) {
  auto &SE = FAM.getResult<ScalarEvolutionAnalysis>(F);
  SmallVector<AccessGroup, 0> Groups;
  // Groups that can still grow, least recently used first. The limit keeps
  // large blocks linear.
  constexpr unsigned MaxOpenGroups = 16;
  SmallVector<unsigned, MaxOpenGroups> Open;
  Instruction *Previous = nullptr;
  unsigned Blockers = 0;
  for (const CheckedOperand &Op : Operands) {
    if (!Op.AccessTy)
      continue;
    // Operands are in program order. A new block, or an instruction that may
    // not reach the next one, ends every group.
    if (!Previous || Previous->getParent() != Op.Inst->getParent() ||
        !isGuaranteedToTransferExecutionToSuccessor(
            Previous->getIterator(), Op.Inst->getIterator(), UINT_MAX))
      Open.clear();
    else
      Blockers += count_if(
          make_range(Previous->getIterator(), Op.Inst->getIterator()),
          [&](const Instruction &I) { return mayEndLifetime(I, TLI); });
    Previous = Op.Inst;

    TypeSize Size = DL.getTypeStoreSize(Op.AccessTy);
    if (Size.isScalable() || Size.getFixedValue() > MaxRangeConstant ||
        Op.Pointer->getType()->getPointerAddressSpace() != 0 ||
        (Options.hasTBI() && Size.isZero()) || // Has no tag check.
        isDefinitelyNonFlexFat(Op.Pointer))
      continue;
    const SCEV *Start = SE.getSCEV(Op.Pointer);
    if (SE.getTypeSizeInBits(Start->getType()) != 64)
      continue;

    // An equal pointer base is part of a constant difference.
    std::optional<APInt> Offset;
    auto It = find_if(reverse(Open), [&](unsigned G) {
      Offset = SE.computeConstantDifference(Start, Groups[G].Start);
      return Offset && Offset->abs().ule(MaxRangeConstant);
    });
    unsigned Index = Groups.size();
    if (It != Open.rend()) {
      Index = *It;
      Open.erase(std::next(It).base());
    } else {
      if (Open.size() == MaxOpenGroups)
        Open.erase(Open.begin());
      Groups.push_back({Start, {}});
      Offset = APInt(64, 0);
    }
    Groups[Index].Members.push_back({Op, Offset->getSExtValue(), Blockers});
    Open.push_back(Index);
  }
  return Groups;
}

// Emit one check before the first of the members that share a companion base,
// and add those members to Covered. Members that need no check take no part,
// and a lone one keeps its own.
//
// Scalar evolution looks through calls that return an argument, for example,
// but the slot of such a result is recovered from the result itself. Members at
// constant distances can therefore have different bases.
bool FlexFatSanitizer::emitAccessGroupChecks(
    const AccessGroup &Group, SmallPtrSetImpl<Instruction *> &Covered) {
  if (Group.Members.size() < 2)
    return false;
  MapVector<Value *, SmallVector<AccessGroup::Member, 4>> MembersByBase;
  for (const AccessGroup::Member &M : Group.Members) {
    TypeSize Size = DL.getTypeStoreSize(M.Access.AccessTy);
    BoundsRecord PtrBounds = getBounds(M.Access.Pointer);
    if (!isStaticallyInBounds(PtrBounds, getCheckedSize(Size), M.Access.Kind))
      MembersByBase[PtrBounds.CompanionBase].push_back(M);
  }

  bool Modified = false;
  auto Const = [&](int64_t V) { return ConstantInt::getSigned(IntptrTy, V); };
  for (const auto &[Base, Members] : MembersByBase) {
    if (Members.size() < 2)
      continue;
    AccessRange Bytes;
    SmallVector<CheckedOperand, 4> Accesses;
    const AccessGroup::Member &First = Members.front();
    for (const AccessGroup::Member &M : Members) {
      TypeSize Size = DL.getTypeStoreSize(M.Access.AccessTy);
      Bytes.add(M.Access, M.Offset - First.Offset, getCheckedBytes(Size));
      Accesses.push_back(M.Access);
      Covered.insert(M.Access.Inst);
    }
    bool CheckTagOnce =
        Options.hasTBI() && First.Blockers == Members.back().Blockers;
    emitRangeCheck({First.Access.Pointer, Const(Bytes.Low),
                    Const(Bytes.End - Bytes.Low), Const(Bytes.Last),
                    First.Access.Inst, Bytes.LowAccess, Bytes.LastAccess,
                    Accesses, CheckTagOnce ? Const(0) : nullptr});
    ++NumGroupChecks;
    NumGroupAccessesCovered += Members.size();
    Modified = true;
  }
  return Modified;
}

void FlexFatSanitizer::emitRangeCheck(const RangeCheck &Range) {
  BoundsRecord RootBounds = getBounds(Range.Root);
  // Scalar evolution may prove that the object is a stack or global one.
  if (RootBounds.Kind == BaseKind::NonFlexFat)
    return;
  IRBuilder<> B(Range.InsertBefore);
  B.SetNoSanitizeMetadata();
  B.SetCurrentDebugLocation(Range.LastAccess.Inst->getDebugLoc());
  Value *RootInt = rawPointer(B, Range.Root);
  Value *BaseInt = rawPointer(B, RootBounds.CompanionBase);
  Value *Size = getBaseSize(B, RootBounds.CompanionBase, BaseInt);
  emitOobCheck(B, B.CreateAdd(RootInt, Range.Offset), BaseInt, Size, 0,
               Range.Length, Range.InsertBefore, Range.LowAccess.Kind, &Range,
               B.CreateAdd(RootInt, Range.Last));
  if (!Options.hasTBI())
    return;

  // The members are in the slot of the root now, whatever happens to the object
  // later, so their tag checks can use its geometry.
  //
  // If nothing can free the object before the last member, one tag check does
  // for all of them. They have the same tag: the offsets between addresses of
  // one slot are too small to carry into it. If it is wrong, the first member
  // is the one to report. A generation in the slot that a member itself
  // overwrites, with a store that starts in bounds but is too wide, goes
  // unnoticed until the next check.
  Value *Origin = RecoveredBaseOrigins.lookup(RootBounds.CompanionBase);
  GeometryRecord G =
      getTemporalGeometry(Origin ? Origin : RootBounds.CompanionBase);
  if (!Range.First) {
    NumTagAccessesBlocked += Range.Members.size();
    for (const CheckedOperand &Op : Range.Members)
      SpatialGeometry[{Op.Inst, Op.Pointer}] = G;
    return;
  }
  const CheckedOperand &First = Range.Members.front();
  B.SetInsertPoint(Range.InsertBefore);
  B.SetCurrentDebugLocation(First.Inst->getDebugLoc());
  Value *Tagged =
      B.CreateAdd(B.CreatePtrToInt(Range.Root, IntptrTy), Range.First);
  Value *Length =
      B.CreateTypeSize(IntptrTy, DL.getTypeStoreSize(First.AccessTy));
  emitTagCheck(B, G, Tagged, Length, First.Kind, Range.InsertBefore)
      ->setCannotMerge();
  for (const CheckedOperand &Op : Range.Members)
    Op.Inst->setMetadata("flexfat.temporal", emptyMetadata());
  ++NumRangeTagChecks;
  NumTagAccessesCovered += Range.Members.size();
}

bool FlexFatSanitizer::instrumentFunction(Function &F,
                                          FunctionAnalysisManager &FAM) {
  if (!shouldInstrumentFunction(F))
    return false;

  Bounds.clear();
  StoreEscapeOperands.clear();
  StoreEscapeBoundsSources.clear();
  RecoveredBases.clear();
  RecoveredBaseOrigins.clear();
  Geometries.clear();
  BaseSizes.clear();
  AccessLengths.clear();
  SpatialGeometry.clear();
  AddedHelperIR = false;
  bool Modified = false;
  // Record every operand before inserting any instructions.
  SmallVector<CheckedOperand, 16> Operands;
  for (Instruction &I : instructions(F))
    if (!I.hasMetadata(LLVMContext::MD_nosanitize))
      collectOperands(&I, Operands);

  SmallVector<CheckedOperand, 16> TemporalAccesses;
  if (Options.hasTBI())
    for (CheckedOperand Op : Operands) {
      if (!(Op.AccessTy || Op.Length) ||
          Op.Inst->getMetadata("flexfat.temporal") ||
          isDefinitelyNonFlexFat(Op.Pointer))
        continue;
      Value *&Length = AccessLengths[Op.Inst];
      if (!Length) {
        IRBuilder<> B(Op.Inst);
        B.SetNoSanitizeMetadata();
        Length = Op.AccessTy
                     ? B.CreateTypeSize(IntptrTy,
                                        DL.getTypeStoreSize(Op.AccessTy))
                     : B.CreateZExtOrTrunc(Op.Length, IntptrTy);
      }
      Op.Length = Length;
      if (auto *C = dyn_cast<ConstantInt>(Length); !C || !C->isZero())
        TemporalAccesses.push_back(Op);
    }
  erase_if(Operands, [this](const CheckedOperand &Op) {
    return shouldSkipInstruction(Op.Inst);
  });

  // A slot only depends on the address, so one check is enough for the bounds
  // even if the object is freed between two accesses.
  SmallVector<RangeCheck, 4> LoopRanges;
  SmallVector<AccessGroup, 0> Groups;
  SmallPtrSet<Instruction *, 16> Covered;
  auto RemoveCovered = [&] {
    erase_if(Operands, [&](const CheckedOperand &Op) {
      return Op.AccessTy && Covered.contains(Op.Inst);
    });
  };
  if (Options.LoopRangeChecks && !F.hasOptNone()) {
    planLoopRanges(F, FAM, Operands, LoopRanges, Covered);
    RemoveCovered();
    Groups = planAccessGroups(F, FAM, Operands);
    for (const RangeCheck &Range : LoopRanges)
      emitRangeCheck(Range);
    Modified |= !LoopRanges.empty();
  }

  for (const CheckedOperand &Op : Operands) {
    Value *Ptr = Op.Kind == CheckKind::StoreEscape
                     ? getStoreEscapeOperands(Op.Pointer).first
                     : Op.Pointer;
    if (Ptr->getType()->isPointerTy())
      (void)getBounds(Ptr);
  }

  for (const AccessGroup &Group : Groups)
    Modified |= emitAccessGroupChecks(Group, Covered);
  RemoveCovered();
  for (Instruction *I : Covered)
    markInstrumented(I);
  erase_if(TemporalAccesses, [](const CheckedOperand &A) {
    return A.Inst->hasMetadata("flexfat.temporal");
  });

  for (const CheckedOperand &A : TemporalAccesses)
    if (!shouldSkipInstruction(A.Inst)) {
      BoundsRecord B = getBounds(A.Pointer);
      if (B.Kind != BaseKind::NonFlexFat) {
        Value *Root = RecoveredBaseOrigins.lookup(B.CompanionBase);
        SpatialGeometry[{A.Inst, A.Pointer}] =
            getTemporalGeometry(Root ? Root : B.CompanionBase);
      }
    }
  // Without a spatial check, derive temporal metadata from the actual access
  // pointer.
  for (const CheckedOperand &A : TemporalAccesses)
    if (!SpatialGeometry.count({A.Inst, A.Pointer}))
      (void)getTemporalGeometry(A.Pointer);
  for (const CheckedOperand &Op : Operands)
    Modified |=
        Op.AccessTy ? instrumentMemoryAccess(Op.Inst, Op.Pointer, Op.AccessTy,
                                             Op.Kind)
        : Op.Length
            ? instrumentPointerCheck(Op.Inst, Op.Pointer, 0, Op.Length, Op.Kind)
            : instrumentPointerEscape(Op.Inst, Op.Pointer, Op.Kind);
  // A fatal spatial failure cannot continue into the temporal observation.
  // Its successful edge also proves that the companion base names this slot.
  for (const CheckedOperand &Access : TemporalAccesses)
    Modified |= instrumentTemporal(Access);
  if (Modified && Options.hasTBI())
    invalidateTemporalAttributes(F);
  return Modified || AddedHelperIR;
}

bool FlexFatSanitizer::run(ModuleAnalysisManager &MAM) {
  auto &FAM = MAM.getResult<FunctionAnalysisManagerModuleProxy>(M).getManager();
  LLVM_DEBUG(dbgs() << "[FlexFat] Running on module: " << M.getName() << "\n");

  bool Modified = false;
  SmallPtrSet<Function *, 16> TemporalFunctions;
  for (Function &F : M) {
    if (Options.InternalModuleSetupOnly_) {
      // Remove attributes that would become invalid after temporal checks
      // are added, before the optimizer can use them to eliminate accesses.
      if (Options.hasTBI() && shouldInstrumentFunction(F)) {
        TemporalFunctions.insert(&F);
        Modified |= invalidateTemporalAttributes(F);
      }
    } else if (instrumentFunction(F, FAM)) {
      Modified = true;
      if (Options.hasTBI())
        TemporalFunctions.insert(&F);
    }
  }
  // Call-site attributes are independent of the callee's attributes. Do this
  // after visiting all functions so caller/callee ordering does not matter.
  if (!TemporalFunctions.empty())
    for (Function &F : M)
      for (BasicBlock &BB : F)
        for (Instruction &I : BB)
          if (auto *CB = dyn_cast<CallBase>(&I))
            if (auto *Callee = dyn_cast<Function>(
                    CB->getCalledOperand()->stripPointerCastsAndAliases());
                TemporalFunctions.contains(Callee))
              Modified |= invalidateTemporalAttributes(*CB);

  // Storage layouts have distinct link ABIs from each other.
#ifdef FLEXFAT_CUSTOM_CONFIG
  StringRef Layout = Options.TBI == FlexFatTBIMode::PriorByte
                         ? "prior_byte_custom_v3"
                         : "last_byte_custom_v2";
#else
  StringRef Layout =
      Options.TBI == FlexFatTBIMode::PriorByte      ? "prior_byte_pow2_v3"
      : Options.TBI == FlexFatTBIMode::LastByte     ? "last_byte_pow2_v2"
      : Options.TBI == FlexFatTBIMode::PackedShadow ? "packed_shadow_pow2_v1"
                                                    : "v7";
#endif
  std::string CtorName = ("__flexfat_tbi_ctor_" + Layout).str();
  if (Options.hasTBI() && !M.getFunction(CtorName)) {
    auto &Ctx = M.getContext();
    auto *Ty = FunctionType::get(Type::getVoidTy(Ctx), false);
    auto ABI = M.getOrInsertFunction(("__flexfat_tbi_abi_" + Layout).str(), Ty);
    auto *Ctor =
        Function::Create(Ty, GlobalValue::InternalLinkage, CtorName, &M);
    IRBuilder<> B(BasicBlock::Create(Ctx, "entry", Ctor));
    B.SetNoSanitizeMetadata();
    B.CreateCall(ABI);
    B.CreateRetVoid();
    appendToGlobalCtors(M, Ctor, 0);
    appendToUsed(M, {Ctor});
    Modified = true;
  }

  return Modified;
}

} // anonymous namespace

FlexFatSanitizerPass::FlexFatSanitizerPass(
    const FlexFatSanitizerOptions &Options)
    : Options(Options) {}

PreservedAnalyses FlexFatSanitizerPass::run(Module &M,
                                            ModuleAnalysisManager &MAM) {
#ifdef FLEXFAT_CUSTOM_CONFIG
  if (Options.hasTBI() && (Options.TBI == FlexFatTBIMode::Shadow ||
                           Options.TBI == FlexFatTBIMode::PackedShadow)) {
    M.getContext().emitError(
        Options.TBI == FlexFatTBIMode::PackedShadow
            ? "FlexFat TBI packed-shadow storage requires a POW2 build"
            : "FlexFat TBI shadow storage requires a POW2 build");
    return PreservedAnalyses::all();
  }
#endif
  FlexFatSanitizer Sanitizer(M, Options);
  if (!Sanitizer.run(MAM))
    return PreservedAnalyses::all();

  return PreservedAnalyses::none();
}
