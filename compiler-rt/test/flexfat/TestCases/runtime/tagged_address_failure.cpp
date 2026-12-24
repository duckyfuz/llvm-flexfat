// REQUIRES: tbi
// RUN: %clangxx -DLAUNCHER %s -o %t.launcher
// RUN: %clangxx_flexfat %s -o %t
// RUN: not %run %t.launcher %t 2>&1 | FileCheck %s

#ifdef LAUNCHER
#include <assert.h>
#include <errno.h>
#include <linux/filter.h>
#include <linux/seccomp.h>
#include <stddef.h>
#include <sys/prctl.h>
#include <sys/syscall.h>
#include <unistd.h>

int main(int argc, char **argv) {
  sock_filter denyTaggedAddresses[] = {
      BPF_STMT(BPF_LD | BPF_W | BPF_ABS, offsetof(seccomp_data, nr)),
      BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, __NR_prctl, 0, 3),
      BPF_STMT(BPF_LD | BPF_W | BPF_ABS, offsetof(seccomp_data, args[0])),
      BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, PR_SET_TAGGED_ADDR_CTRL, 0, 1),
      BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_ERRNO | EPERM),
      BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_ALLOW),
  };
  sock_fprog program = {6, denyTaggedAddresses};
  assert(!prctl(PR_SET_NO_NEW_PRIVS, 1, 0, 0, 0));
  assert(!prctl(PR_SET_SECCOMP, SECCOMP_MODE_FILTER, &program));
  execv(argv[1], argv + 1);
}
#else
int main() {}
#endif
// CHECK: FLEXFAT initialization failed: PR_SET_TAGGED_ADDR_CTRL, errno=1
