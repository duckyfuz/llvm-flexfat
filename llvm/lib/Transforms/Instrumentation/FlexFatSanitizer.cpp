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

STATISTIC(NumRangeChecks, "Number of range checks emitted");
STATISTIC(NumRangeAccesses, "Number of accesses covered by a range check");
STATISTIC(NumRangeTagChecks, "Number of tag checks emitted with a range check");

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
  /// Cleared once a range check covers the bounds.
  bool NeedsBounds = true;
  /// The bytes of an access that needs a tag check.
  Value *TagLength = nullptr;
  /// A pointer known to be in the same slot, if not Pointer itself.
  Value *SlotPointer = nullptr;
};

/// Accesses at constant distances from each other that are checked together.
/// All of them execute once the check is reached. Those of a loop move by Step
/// in each iteration.
struct RangeCheck {
  const SCEV *Start; // Address of the first access. Only valid while planning.
  APInt Step;
  unsigned Blockers; // Instructions before it that may end a lifetime.
  Value *Root;
  Value *Offset; // Start, relative to Root.
  Value *Travel; // Distance between the first and the last iteration.
  Instruction *InsertBefore;
  bool CheckTagOnce = true;                      // Nothing can free the object.
  SmallVector<CheckedOperand *, 4> Members = {}; // In order of execution.
  // The bytes that one iteration covers, relative to the first access.
  int64_t Low = 0;                            // Lowest access start.
  int64_t Last = 0;                           // Start of the one ending last.
  int64_t End = 0;                            // End of the last checked byte.
  const CheckedOperand *LowAccess = nullptr;  // The access at Low.
  const CheckedOperand *LastAccess = nullptr; // The access at Last.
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
  GeometryRecord &getGeometry(IRBuilder<> &B, Value *Ptr);
  GeometryRecord emitGeometry(IRBuilder<> &B, Value *Ptr);
  void materializeTemporalGeometry(IRBuilder<> &B, GeometryRecord &G);
  GeometryRecord &getTemporalGeometry(Value *Ptr);
  GeometryRecord &getSlotGeometry(const CheckedOperand &Access);
  // Set when bounds recovery or escape sanitization adds helper instructions,
  // even if no check follows.
  bool AddedHelperIR = false;

  FunctionCallee getReportOobFn();

  bool instrumentFunction(Function &F, FunctionAnalysisManager &FAM);
  bool canJoinRange(const CheckedOperand &Op);
  void addToRange(SmallVectorImpl<RangeCheck> &Ranges, size_t FirstOpen,
                  CheckedOperand &Op, const SCEV *Start, const APInt &Step,
                  unsigned Blockers, ScalarEvolution &SE);
  void planLoopRanges(Function &F, FunctionAnalysisManager &FAM,
                      ArrayRef<CheckedOperand *> Accesses,
                      SmallVectorImpl<RangeCheck> &Ranges);
  void planBlockRanges(Function &F, FunctionAnalysisManager &FAM,
                       ArrayRef<CheckedOperand *> Accesses,
                       SmallVectorImpl<RangeCheck> &Ranges);
  void emitRangeCheck(const RangeCheck &Range);
  /// The width to check, or zero to check only the start address.
  uint64_t getCheckedSize(TypeSize AccessSize) const {
    return Options.CheckWholeAccess ? AccessSize.getFixedValue() : 0;
  }
  static bool isStaticallyInBounds(const BoundsRecord &PtrBounds,
                                   uint64_t FixedAccessSize, CheckKind Kind);
  void collectOperands(Instruction *I,
                       SmallVectorImpl<CheckedOperand> &Operands);
  void instrumentTemporal(const CheckedOperand &Access);
  CallInst *emitTagCheck(IRBuilder<> &B, const GeometryRecord &G, Value *Tagged,
                         Value *Length, CheckKind Kind,
                         Instruction *InsertBefore);
  Value *rawPointer(IRBuilder<> &IRB, Value *Ptr, const Twine &Name = "") {
    if (auto It = Geometries.find(Ptr);
        It != Geometries.end() && It->second.Raw)
      return It->second.Raw;
    return stripTag(IRB, IRB.CreatePtrToInt(Ptr, IntptrTy, Name));
  }
  Value *stripTag(IRBuilder<> &B, Value *Int) {
    return Options.hasTBI()
               ? B.CreateAnd(Int, B.getInt64(0x00ffffffffffffffULL),
                             "flexfat.raw")
               : Int;
  }
  bool instrumentMemoryAccess(const CheckedOperand &Op);
  bool instrumentPointerEscape(Instruction *I, Value *Ptr, CheckKind Kind);
  // Check-only pointer and path predicate. Never change the program's store.
  DenseMap<Value *, std::pair<Value *, Value *>> StoreEscapeOperands;
  DenseMap<Value *, Value *> StoreEscapeBoundsSources;
  std::pair<Value *, Value *> getStoreEscapeOperands(Value *Ptr);
  bool instrumentPointerCheck(Instruction *I, Value *Ptr,
                              uint64_t FixedAccessSize, Value *DynAccessSize,
                              CheckKind Kind);
  BoundsRecord getBounds(Value *Ptr);
  /// Bounds without emitting IR, unknown for a select or PHI of allocations.
  /// CompanionBase is the unrecovered root.
  BoundsRecord analyzeBounds(Value *Ptr);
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
  Instruction *splitIf(Value *Cond, Instruction *Before, bool Unreachable,
                       MDNode *Weights = nullptr);
  MDNode *emptyMetadata() { return MDNode::get(M.getContext(), {}); }

  void emitOobCheck(IRBuilder<> &IRB, Value *PtrInt, Value *Base,
                    Value *AllocSize, Value *AccessSize,
                    Instruction *InsertBefore, CheckKind Kind,
                    const RangeCheck *Range = nullptr,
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
  FunctionCallee ReportOobFn = M.getOrInsertFunction(
      "__flexfat_report_oob",
      FunctionType::get(
          Type::getVoidTy(M.getContext()),
          {IntptrTy, IntptrTy, IntptrTy, Type::getInt32Ty(M.getContext())},
          false));
  if (auto *F = dyn_cast<Function>(ReportOobFn.getCallee())) {
    F->addFnAttr(Attribute::NoReturn);
    // inaccessibleMemOnly: prevents the branch from being eliminated
    // as "dead" if the optimizer can't prove OOB is impossible.
    F->setMemoryEffects(MemoryEffects::inaccessibleMemOnly());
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

void FlexFatSanitizer::emitOobCheck(IRBuilder<> &IRB, Value *PtrInt,
                                    Value *Base, Value *AllocSize,
                                    Value *AccessSize,
                                    Instruction *InsertBefore, CheckKind Kind,
                                    const RangeCheck *Range,
                                    Value *LastPtrInt) {
  // The allocator reserves a trailing byte in every mode. Keep it available
  // for legal one-past escapes, but exclude it from memory accesses.
  Value *AccessBound = !isEscapeCheck(Kind)
                           ? IRB.CreateSub(AllocSize, IRB.getInt64(1))
                           : AllocSize;
  Value *Diff = IRB.CreateSub(PtrInt, Base);
  Value *IsOOB = nullptr;
  if (!AccessSize) {
    // The allocator reserves a trailing byte, so legal requested-object
    // one-past pointers remain strictly inside the slot. Reject slot-boundary
    // escapes before storing/reloading them can recover a neighbouring base.
    IsOOB = IRB.CreateICmpUGE(Diff, AccessBound);
    // Without TBI, the address -1 equals the unlimited size of foreign memory.
    if (isEscapeCheck(Kind) && !Options.hasTBI())
      IsOOB = IRB.CreateAnd(
          IsOOB, IRB.CreateICmpNE(AllocSize, IRB.getInt64(-1)));
  } else {
    Value *TooWide = IRB.CreateICmpUGT(AccessSize, AccessBound);
    Value *Limit = IRB.CreateSub(AccessBound, AccessSize);
    Value *PastEnd = IRB.CreateICmpUGT(Diff, Limit);
    IsOOB = IRB.CreateOr(TooWide, PastEnd);
  }

  // Foreign memory has no bounds, but a range around the null pointer wraps and
  // fails the check. Test for that only after a failure: the weights keep both
  // conditions from being merged into the hot path.
  Instruction *OobTerm =
      splitIf(IsOOB, InsertBefore, /*Unreachable=*/!Range,
              Range ? MDBuilder(M.getContext()).createUnlikelyBranchWeights()
                    : nullptr);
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
  OobTerm =
      splitIf(B.CreateICmpNE(AllocSize, ConstantInt::getSigned(IntptrTy, -1)),
              OobTerm, /*Unreachable=*/true);
  // A range can start in bounds. The access that ends last is then out of
  // bounds itself. Report the one or the other, from where it is.
  B.SetInsertPoint(OobTerm);
  Value *LowIsOOB = B.CreateICmpUGE(Diff, AccessBound);
  Value *LowIsWrite = IsWrite(Range->LowAccess->Kind);
  Value *LastIsWrite = IsWrite(Range->LastAccess->Kind);
  DebugLoc LowLoc = Range->LowAccess->Inst->getDebugLoc();
  DebugLoc LastLoc = Range->LastAccess->Inst->getDebugLoc();
  // Merged calls would lose their locations.
  if (LowLoc == LastLoc) {
    Value *Pointer = B.CreateSelect(LowIsOOB, PtrInt, LastPtrInt);
    if (LowIsWrite != LastIsWrite)
      LowIsWrite = B.CreateSelect(LowIsOOB, LowIsWrite, LastIsWrite);
    Report(OobTerm, Pointer, LowIsWrite, LowLoc)->setCannotMerge();
    return;
  }
  Instruction *LowTerm = splitIf(LowIsOOB, OobTerm, /*Unreachable=*/true);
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

Instruction *FlexFatSanitizer::splitIf(Value *Cond, Instruction *Before,
                                       bool Unreachable, MDNode *Weights) {
  Instruction *Then =
      SplitBlockAndInsertIfThen(Cond, Before, Unreachable, Weights);
  markNoSanitize(Then);
  return Then;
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

// The geometry of the slot that an access is in.
GeometryRecord &
FlexFatSanitizer::getSlotGeometry(const CheckedOperand &Access) {
  Value *Base =
      getBounds(Access.SlotPointer ? Access.SlotPointer : Access.Pointer)
          .CompanionBase;
  Value *Origin = RecoveredBaseOrigins.lookup(Base);
  return getTemporalGeometry(Origin ? Origin : Base);
}

GeometryRecord FlexFatSanitizer::emitGeometry(IRBuilder<> &B, Value *Ptr) {
  GeometryRecord G;
  G.Tagged = B.CreatePtrToInt(Ptr, IntptrTy, "flexfat.root.int");
  G.Raw = stripTag(B, G.Tagged);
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

BoundsRecord FlexFatSanitizer::analyzeBounds(Value *Ptr) {
  if (isDefinitelyNonFlexFat(Ptr))
    return {Ptr, nullptr, BaseKind::NonFlexFat, UINT64_MAX};

  if (auto *GEP = dyn_cast<GEPOperator>(Ptr)) {
    BoundsRecord Result = analyzeBounds(GEP->getPointerOperand());
    advanceStaticBound(Result.StaticUpperBound, GEP);
    return Result;
  }
  if (isa<BitCastOperator, AddrSpaceCastOperator, FreezeInst>(Ptr))
    return analyzeBounds(cast<User>(Ptr)->getOperand(0));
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
    BoundsRecord TrueInfo = analyzeBounds(Select->getTrueValue());
    BoundsRecord FalseInfo = analyzeBounds(Select->getFalseValue());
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
  Value *SizeInt = nullptr;
  if (DynAccessSize)
    SizeInt = IRB.CreateZExtOrTrunc(DynAccessSize, IntptrTy);

  Instruction *CheckInsertBefore = I;
  std::optional<IRBuilder<>> GuardedIRB;
  IRBuilder<> *CheckIRB = &IRB;
  if (SizeInt) {
    Value *NonZero = IRB.CreateICmpNE(SizeInt, ConstantInt::get(IntptrTy, 0));
    Instruction *ThenTerm = splitIf(NonZero, I, /*Unreachable=*/false);
    GuardedIRB.emplace(ThenTerm);
    GuardedIRB->SetNoSanitizeMetadata();
    CheckIRB = &*GuardedIRB;
    CheckInsertBefore = ThenTerm;
  }

  Value *AllocSize = getBaseSize(*CheckIRB, BasePtr, BasePtrInt);

  if (FixedAccessSize)
    SizeInt = ConstantInt::get(IntptrTy, FixedAccessSize);
  emitOobCheck(*CheckIRB, PtrInt, BasePtrInt, AllocSize, SizeInt,
               CheckInsertBefore, Kind);
  return true;
}

bool FlexFatSanitizer::instrumentMemoryAccess(const CheckedOperand &Op) {
  uint64_t Fixed = 0;
  Value *Length = Op.TagLength ? Op.TagLength : Op.Length;
  if (Op.AccessTy) {
    TypeSize Size = DL.getTypeStoreSize(Op.AccessTy);
    if (!Size.isScalable()) {
      Fixed = getCheckedSize(Size);
      Length = nullptr;
    } else if (!Length) {
      if (getBounds(Op.Pointer).Kind == BaseKind::NonFlexFat)
        return false;
      IRBuilder<> B(Op.Inst);
      B.SetNoSanitizeMetadata();
      Length = B.CreateTypeSize(IntptrTy, Size);
    }
  }
  return instrumentPointerCheck(Op.Inst, Op.Pointer, Fixed, Length, Op.Kind);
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
      CheckBefore = splitIf(Defined, I, /*Unreachable=*/false);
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
void FlexFatSanitizer::instrumentTemporal(const CheckedOperand &Access) {
  Instruction *CheckBefore = Access.Inst;
  IRBuilder<> B(CheckBefore);
  B.SetNoSanitizeMetadata();
  if (!isa<ConstantInt>(Access.TagLength)) {
    CheckBefore =
        splitIf(B.CreateICmpNE(Access.TagLength, ConstantInt::get(IntptrTy, 0)),
                CheckBefore, /*Unreachable=*/false);
    B.SetInsertPoint(CheckBefore);
  }
  // A proven same-slot root shares geometry, never the actual pointer tag.
  const GeometryRecord &G = getSlotGeometry(Access);
  Value *Tagged = G.Tagged;
  auto *Cast = dyn_cast<PtrToIntInst>(Tagged);
  if (!Cast || Cast->getPointerOperand() != Access.Pointer)
    Tagged = B.CreatePtrToInt(Access.Pointer, IntptrTy);
  emitTagCheck(B, G, Tagged, Access.TagLength, Access.Kind, CheckBefore);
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
  Instruction *Failure =
      splitIf(B.CreateNot(Valid), InsertBefore, /*Unreachable=*/true,
              MDBuilder(M.getContext()).createBranchWeights(1, 1048575));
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
    bool Meets = SE.getURemExpr(Distance, SE.getConstant(Step))->isZero() ||
                 (Step.isPowerOf2() &&
                  SE.getMinTrailingZeros(Start) >= Step.logBase2() &&
                  isMultipleBelow(BoundValue, Step));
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

// Whether an access can share a check with others.
bool FlexFatSanitizer::canJoinRange(const CheckedOperand &Op) {
  if (!Op.AccessTy || isDefinitelyNonFlexFat(Op.Pointer))
    return false;
  // An access of no bytes has no tag check. Scalar evolution looks through a
  // returned argument, but the slot is recovered from the result, and may be
  // another one.
  TypeSize Size = DL.getTypeStoreSize(Op.AccessTy);
  return !Size.isScalable() && !Size.isZero() &&
         Size.getFixedValue() <= MaxRangeConstant &&
         Op.Pointer->getType()->getPointerAddressSpace() == 0 &&
         DL.getIndexTypeSizeInBits(Op.Pointer->getType()) == 64 &&
         !isDerivedFromReturnedArgument(Op.Pointer) &&
         !isStaticallyInBounds(analyzeBounds(Op.Pointer), getCheckedSize(Size),
                               Op.Kind);
}

// Add an access to a range at a constant distance, or start a new one. Only
// the last ranges from FirstOpen on are searched, to keep this linear.
void FlexFatSanitizer::addToRange(SmallVectorImpl<RangeCheck> &Ranges,
                                  size_t FirstOpen, CheckedOperand &Op,
                                  const SCEV *Start, const APInt &Step,
                                  unsigned Blockers, ScalarEvolution &SE) {
  std::optional<APInt> Distance;
  auto Open =
      MutableArrayRef<RangeCheck>(Ranges).drop_front(FirstOpen).take_back(16);
  auto It = find_if(reverse(Open), [&](const RangeCheck &R) {
    // An equal pointer base is part of a constant difference.
    Distance = SE.computeConstantDifference(Start, R.Start);
    return R.Step == Step && Distance && Distance->abs().ule(MaxRangeConstant);
  });
  bool IsNew = It == Open.rend();
  if (IsNew) {
    Value *Zero = ConstantInt::get(IntptrTy, 0);
    Ranges.push_back({Start, Step, Blockers, Op.Pointer, Zero, Zero, Op.Inst});
  }
  RangeCheck &R = IsNew ? Ranges.back() : *It;
  int64_t Low = IsNew ? 0 : Distance->getSExtValue();
  int64_t End = Low + std::max<uint64_t>(
                          getCheckedSize(DL.getTypeStoreSize(Op.AccessTy)), 1);
  if (IsNew || Low < R.Low) {
    R.Low = Low;
    R.LowAccess = &Op;
  }
  if (IsNew || End > R.End) {
    R.Last = Low;
    R.End = End;
    R.LastAccess = &Op;
  }
  R.CheckTagOnce = R.Blockers == Blockers;
  R.Members.push_back(&Op);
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
                                      ArrayRef<CheckedOperand *> Accesses,
                                      SmallVectorImpl<RangeCheck> &Ranges) {
  auto &LI = FAM.getResult<LoopAnalysis>(F);
  auto &DT = FAM.getResult<DominatorTreeAnalysis>(F);
  MapVector<Loop *, SmallVector<CheckedOperand *, 8>> LoopAccesses;
  for (CheckedOperand *Op : Accesses)
    if (Loop *L = LI.getLoopFor(Op->Inst->getParent()); L && L->isInnermost())
      LoopAccesses[L].push_back(Op);

  // Checks that need no scalar evolution, so that preheaders can be added
  // before it is computed.
  bool AddedPreheader = false;
  LoopAccesses.remove_if([&](auto &Entry) {
    auto &[L, Accesses] = Entry;
    // The latch must be the only exit, so each iteration runs to its end.
    BasicBlock *Latch = L->getLoopLatch();
    LoopBlocksRPO RPO(L);
    RPO.perform(&LI);
    if (!Latch || L->getExitingBlock() != Latch ||
        containsIrreducibleCFG<const BasicBlock *>(RPO, LI) ||
        !all_of(L->blocks(), [](const BasicBlock *BB) {
          return isGuaranteedToTransferExecutionToSuccessor(BB);
        }))
      return true;
    erase_if(Accesses, [&](const CheckedOperand *Op) {
      return !DT.dominates(Op->Inst->getParent(), Latch);
    });
    if (Accesses.empty())
      return true;
    // The others execute in this order, since all of them dominate the latch.
    sort(Accesses, [&](const CheckedOperand *A, const CheckedOperand *B) {
      return DT.dominates(A->Inst, B->Inst);
    });
    if (L->getLoopPreheader())
      return false;
    bool Added =
        InsertPreheaderForLoop(L, &DT, &LI, nullptr, /*PreserveLCSSA=*/false);
    AddedPreheader |= Added;
    return !Added;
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
        !Expander.isSafeToExpandAt(Backedges, InsertBefore))
      continue;
    auto *Branch = dyn_cast<BranchInst>(L->getLoopLatch()->getTerminator());
    uint64_t CountIfTooSmall =
        Branch && Branch->isConditional()
            ? getCountIfTooSmall(SE, L, Branch->getCondition(),
                                 !L->contains(Branch->getSuccessor(0)))
            : 0;

    size_t FirstRange = Ranges.size();
    for (CheckedOperand *Op : Accesses) {
      const SCEV *Start = SE.getSCEV(Op->Pointer);
      APInt Step(64, 0);
      if (auto *AR = dyn_cast<SCEVAddRecExpr>(Start);
          AR && AR->getLoop() == L) {
        // The step of a nonlinear address is not constant.
        auto *StepC = dyn_cast<SCEVConstant>(AR->getStepRecurrence(SE));
        if (!StepC || StepC->getAPInt().abs().ugt(MaxRangeConstant))
          continue;
        Step = StepC->getAPInt();
        Start = AR->getStart();
      }
      // An address that does not change needs no count. Any other access must
      // leave the largest slot before the count can be wrong.
      if (!isa<SCEVUnknown>(SE.getPointerBase(Start)) ||
          !SE.isAvailableAtLoopEntry(Start, L) ||
          !Expander.isSafeToExpandAt(Start, InsertBefore) ||
          (!Step.isZero() && CountIfTooSmall != UINT64_MAX &&
           SaturatingMultiply(CountIfTooSmall, Step.abs().getZExtValue()) <
               MaxSlotSize))
        continue;
      addToRange(Ranges, FirstRange, *Op, Start, Step, /*Blockers=*/0, SE);
      Op->NeedsBounds = false;
    }
    if (Ranges.size() == FirstRange)
      continue;

    IRBuilder<> B(InsertBefore);
    B.SetNoSanitizeMetadata();
    // The checks in the loop may not depend on the count, or not on all of it.
    // The branch to the report must be defined all the same.
    auto Expand = [&](const SCEV *S, Type *Ty) {
      Value *V = Expander.expandCodeFor(S, Ty, InsertBefore);
      return isGuaranteedNotToBeUndefOrPoison(V, nullptr, InsertBefore, &DT)
                 ? V
                 : B.CreateFreeze(V);
    };
    Value *Count =
        B.CreateZExt(Expand(Backedges, Backedges->getType()), IntptrTy);
    APInt MaxCount = SE.getUnsignedRangeMax(Backedges).zextOrTrunc(64);
    // An access is followed by the whole loop before its next iteration.
    bool CheckTagOnce = none_of(L->blocks(), [&](const BasicBlock *BB) {
      return any_of(
          *BB, [&](const Instruction &I) { return mayEndLifetime(I, TLI); });
    });
    for (RangeCheck &R : drop_begin(Ranges, FirstRange)) {
      R.Root = cast<SCEVUnknown>(SE.getPointerBase(R.Start))->getValue();
      R.Offset = Expand(SE.removePointerBase(R.Start), IntptrTy);
      // The addresses of a long walk must not wrap around.
      uint64_t Stride = R.Step.abs().getZExtValue();
      Value *Steps = Count;
      if (Stride && MaxCount.ugt(MaxWalk / Stride))
        Steps = B.CreateBinaryIntrinsic(Intrinsic::umin, Count,
                                        B.getInt64(MaxWalk / Stride));
      R.Travel = B.CreateMul(Steps, B.getInt64(Stride), "flexfat.loop.travel");
      R.InsertBefore = InsertBefore;
      R.CheckTagOnce = CheckTagOnce;
    }
    AddedHelperIR = true;
  }
  for (Instruction *I : Expander.getAllInsertedInstructions())
    markNoSanitize(I);
}

// Find the other accesses of one basic block at constant distances. Like
// planLoopRanges, this needs analyses that are still valid.
//
// Every member is certain to execute once the first is reached, so one check
// before the first reports an error exactly when a member's own check would.
void FlexFatSanitizer::planBlockRanges(Function &F,
                                       FunctionAnalysisManager &FAM,
                                       ArrayRef<CheckedOperand *> Accesses,
                                       SmallVectorImpl<RangeCheck> &Ranges) {
  auto &SE = FAM.getResult<ScalarEvolutionAnalysis>(F);
  size_t FirstRange = Ranges.size(), FirstOpen = FirstRange;
  Instruction *Previous = nullptr;
  unsigned Blockers = 0;
  for (CheckedOperand *Op : Accesses) {
    if (!Op->NeedsBounds)
      continue;
    // Accesses of a block are in program order. A new block, or an instruction
    // that may not reach the next one, ends every range.
    if (!Previous || Previous->getParent() != Op->Inst->getParent() ||
        !isGuaranteedToTransferExecutionToSuccessor(
            Previous->getIterator(), Op->Inst->getIterator(), UINT_MAX))
      FirstOpen = Ranges.size();
    else
      Blockers += count_if(
          make_range(Previous->getIterator(), Op->Inst->getIterator()),
          [&](const Instruction &I) { return mayEndLifetime(I, TLI); });
    Previous = Op->Inst;
    addToRange(Ranges, FirstOpen, *Op, SE.getSCEV(Op->Pointer), APInt(64, 0),
               Blockers, SE);
  }

  // A lone access keeps its own check.
  Ranges.erase(
      remove_if(drop_begin(Ranges, FirstRange),
                [](const RangeCheck &R) { return R.Members.size() < 2; }),
      Ranges.end());
  for (const RangeCheck &R : drop_begin(Ranges, FirstRange))
    for (CheckedOperand *Op : R.Members)
      Op->NeedsBounds = false;
}

void FlexFatSanitizer::emitRangeCheck(const RangeCheck &Range) {
  ++NumRangeChecks;
  NumRangeAccesses += Range.Members.size();
  for (CheckedOperand *Op : Range.Members)
    markInstrumented(Op->Inst);
  BoundsRecord RootBounds = getBounds(Range.Root);
  // Scalar evolution may prove that the object is a stack or global one.
  if (RootBounds.Kind == BaseKind::NonFlexFat)
    return;
  IRBuilder<> B(Range.InsertBefore);
  B.SetNoSanitizeMetadata();
  B.SetCurrentDebugLocation(Range.LastAccess->Inst->getDebugLoc());
  auto Const = [&](int64_t V) { return ConstantInt::getSigned(IntptrTy, V); };
  Value *Lowest = Range.Step.isNegative()
                      ? B.CreateSub(Range.Offset, Range.Travel)
                      : Range.Offset;
  Value *Low = B.CreateAdd(Lowest, Const(Range.Low), "flexfat.loop.low");
  Value *Last = B.CreateAdd(B.CreateAdd(Lowest, Range.Travel),
                            Const(Range.Last), "flexfat.loop.last");
  Value *Length = B.CreateAdd(Range.Travel, Const(Range.End - Range.Low),
                              "flexfat.loop.length");
  Value *RootInt = rawPointer(B, Range.Root);
  Value *BaseInt = rawPointer(B, RootBounds.CompanionBase);
  Value *Size = getBaseSize(B, RootBounds.CompanionBase, BaseInt);
  emitOobCheck(B, B.CreateAdd(RootInt, Low), BaseInt, Size, Length,
               Range.InsertBefore, Range.LowAccess->Kind, &Range,
               B.CreateAdd(RootInt, Last));
  if (!Options.hasTBI())
    return;

  // The members are in the slot of the root now, whatever happens to the object
  // later, so their tag checks can use its geometry.
  for (CheckedOperand *Op : Range.Members)
    Op->SlotPointer = Range.Root;
  if (!Range.CheckTagOnce)
    return;

  // Nothing can free the object before the last member, so one tag check does
  // for all of them. They have the same tag: the offsets between addresses of
  // one slot are too small to carry into it. If it is wrong, the first member
  // is the one to report. A generation in the slot that a member itself
  // overwrites, with a store that starts in bounds but is too wide, goes
  // unnoticed until the next check.
  const CheckedOperand &First = *Range.Members.front();
  B.SetInsertPoint(Range.InsertBefore);
  B.SetCurrentDebugLocation(First.Inst->getDebugLoc());
  Value *Tagged =
      B.CreateAdd(B.CreatePtrToInt(Range.Root, IntptrTy), Range.Offset);
  emitTagCheck(B, getSlotGeometry(First), Tagged, First.TagLength, First.Kind,
               Range.InsertBefore)
      ->setCannotMerge();
  for (CheckedOperand *Op : Range.Members)
    Op->TagLength = nullptr;
  ++NumRangeTagChecks;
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
  AddedHelperIR = false;
  bool Modified = false;
  // Record every operand before inserting any instructions.
  SmallVector<CheckedOperand, 16> Operands;
  for (Instruction &I : instructions(F))
    if (!shouldSkipInstruction(&I))
      collectOperands(&I, Operands);

  if (Options.hasTBI()) {
    DenseMap<Instruction *, Value *> Lengths; // Shared by both ends of a copy.
    for (CheckedOperand &Op : Operands) {
      if (!(Op.AccessTy || Op.Length) || isDefinitelyNonFlexFat(Op.Pointer))
        continue;
      Value *&Length = Lengths[Op.Inst];
      if (!Length) {
        IRBuilder<> B(Op.Inst);
        B.SetNoSanitizeMetadata();
        Length = Op.AccessTy
                     ? B.CreateTypeSize(IntptrTy,
                                        DL.getTypeStoreSize(Op.AccessTy))
                     : B.CreateZExtOrTrunc(Op.Length, IntptrTy);
      }
      if (!match(Length, m_Zero()))
        Op.TagLength = Length;
    }
  }

  // A slot only depends on the address, so one check is enough for the bounds
  // even if the object is freed between two accesses.
  SmallVector<RangeCheck, 0> Ranges;
  if (Options.LoopRangeChecks && !F.hasOptNone()) {
    SmallVector<CheckedOperand *, 16> Accesses;
    for (CheckedOperand &Op : Operands)
      if (canJoinRange(Op))
        Accesses.push_back(&Op);
    if (!Accesses.empty()) {
      planLoopRanges(F, FAM, Accesses, Ranges);
      planBlockRanges(F, FAM, Accesses, Ranges);
    }
  }

  for (const CheckedOperand &Op : Operands) {
    Value *Ptr = Op.Kind == CheckKind::StoreEscape
                     ? getStoreEscapeOperands(Op.Pointer).first
                     : Op.Pointer;
    if (Op.NeedsBounds && Ptr->getType()->isPointerTy())
      (void)getBounds(Ptr);
  }
  for (const RangeCheck &Range : Ranges)
    emitRangeCheck(Range);
  for (const CheckedOperand &Op : Operands)
    if (Op.TagLength)
      (void)getSlotGeometry(Op);

  Modified |= !Ranges.empty();
  for (const CheckedOperand &Op : Operands)
    if (Op.NeedsBounds)
      Modified |= Op.AccessTy || Op.Length
                      ? instrumentMemoryAccess(Op)
                      : instrumentPointerEscape(Op.Inst, Op.Pointer, Op.Kind);
  // A fatal spatial failure cannot continue into the temporal observation.
  // Its successful edge also proves that the companion base names this slot.
  for (const CheckedOperand &Op : Operands)
    if (Op.TagLength) {
      instrumentTemporal(Op);
      Modified = true;
    }
  return Modified || AddedHelperIR;
}

bool FlexFatSanitizer::run(ModuleAnalysisManager &MAM) {
  auto &FAM = MAM.getResult<FunctionAnalysisManagerModuleProxy>(M).getManager();
  LLVM_DEBUG(dbgs() << "[FlexFat] Running on module: " << M.getName() << "\n");

  bool Modified = false;
  SmallPtrSet<Function *, 16> TemporalFunctions;
  for (Function &F : M)
    if (Options.InternalModuleSetupOnly_
            ? Options.hasTBI() && shouldInstrumentFunction(F)
            : instrumentFunction(F, FAM)) {
      Modified = true;
      if (Options.hasTBI())
        TemporalFunctions.insert(&F);
    }
  // Remove attributes that temporal checks make invalid. The setup pass does so
  // before the optimizer can use them to eliminate accesses. Wait until all
  // functions are visited, because their checks depend on the attributes of
  // their callees.
  for (Function *F : TemporalFunctions)
    invalidateTemporalAttributes(*F);
  // Call-site attributes are independent of the callee's attributes.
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
  if (Options.TBI == FlexFatTBIMode::Shadow ||
      Options.TBI == FlexFatTBIMode::PackedShadow) {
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
