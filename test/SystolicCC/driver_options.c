// REQUIRES: cfront-clang
//
// What the driver takes and what it refuses, now that lowering from records is its one
// pipeline. The options of the legacy frontend (the recognizer of affine GEMM nests this
// project had, with the pass --affine-matmul-to-systolic and the fallback built on it) are
// refused by name, each saying why, so that a command line written for it does not run as
// something else; gemm-opt is a tool the driver needs, as it needs clang, and without it
// the compile fails where a function has to be handed off. No test here needs gemm-opt.

// The options of the legacy frontend, by every spelling they had.
// RUN: not %systolic-cc --no-generalized-gemm %s -o %t 2>&1 | FileCheck %s --check-prefix=GONE -DOPT=--no-generalized-gemm
// RUN: not %systolic-cc --generalized-gemm %s -o %t 2>&1 | FileCheck %s --check-prefix=GONE -DOPT=--generalized-gemm
// RUN: not %systolic-cc --no-reduction-batches %s -o %t 2>&1 | FileCheck %s --check-prefix=GONE -DOPT=--no-reduction-batches
// RUN: not %systolic-cc --reduction-batches %s -o %t 2>&1 | FileCheck %s --check-prefix=GONE -DOPT=--reduction-batches
// RUN: not %systolic-cc --fp-distribute %s -o %t 2>&1 | FileCheck %s --check-prefix=GONE -DOPT=--fp-distribute
// RUN: not %systolic-cc --no-admit-gather %s -o %t 2>&1 | FileCheck %s --check-prefix=GONE -DOPT=--no-admit-gather
// RUN: not %systolic-cc --admit-gather %s -o %t 2>&1 | FileCheck %s --check-prefix=GONE -DOPT=--admit-gather
// RUN: not %systolic-cc --nest-report %t.tool %s -o %t 2>&1 | FileCheck %s --check-prefix=GONE -DOPT=--nest-report
// RUN: not %systolic-cc --nest-report=%t.tool %s -o %t 2>&1 | FileCheck %s --check-prefix=GONE -DOPT=--nest-report
// GONE: systolic-cc: [[OPT]]{{.*}} was an option of the legacy frontend (the recognizer of affine GEMM nests), which is gone: every nest is lowered from the record gemm-opt writes of it
// And nothing was compiled.
// RUN: not ls %t

// An option the driver never had is an unknown option, as before.
// RUN: not %systolic-cc --affine-matmul-to-systolic %s -o %t 2>&1 | FileCheck %s --check-prefix=UNKNOWN
// UNKNOWN: systolic-cc: unknown option --affine-matmul-to-systolic

// The usage names the options there are, and none of the removed ones.
// RUN: %systolic-cc --help 2>&1 | FileCheck %s --check-prefix=USAGE
// USAGE: [--gemm-opt PATH] [--nest-records FILE] [--allow-scalar-elementwise-offload]
// USAGE-NOT: generalized
// USAGE-NOT: nest-report
// USAGE-NOT: reduction-batches
// USAGE-NOT: fp-distribute
// USAGE-NOT: admit-gather
// USAGE-NOT: records-only

// Without gemm-opt nothing can be handed off: a program with a function inside the C subset
// does not compile, whether its records are to be made or are given.
// RUN: not %systolic-cc --fp-reassociation --gemm-opt %t.nowhere/gemm-opt %s -o %t.none 2>&1 | FileCheck %s --check-prefix=NOTOOL
// RUN: not %systolic-cc --fp-reassociation --gemm-opt %t.nowhere/gemm-opt --nest-records %S/Inputs/records_only.json %s -o %t.none 2>&1 | FileCheck %s --check-prefix=NOTOOL
// NOTOOL: systolic-cc: error: gemm-opt was not found (--gemm-opt, SYSTOLIC_GEMM_OPT, -DSYSTOLIC_GEMM_OPT, {{.*}} or PATH): a nest is lowered only from the record gemm-opt writes of it and where its systolic target hands it off
// RUN: not ls %t.none
// A program with no function inside the subset has nothing to hand off, and needs none.
// RUN: %systolic-cc --fp-reassociation --explain --gemm-opt %t.nowhere/gemm-opt -DHOST_ONLY %s -o %t.host 2>&1 | FileCheck %s --check-prefix=HOST
// HOST: (0 function(s) offloaded
// RUN: %t.host | FileCheck %s --check-prefix=RAN
// RAN: checksum 21.0
// RUN: not grep "gemm-opt" %t.host.systolic/commands.txt

// A tool that makes no record of any function (here one that only fails) is an error, with
// the tool named: the compile does not go on to a program that offloads nothing.
// RUN: not %systolic-cc --fp-reassociation --explain --gemm-opt /bin/false %s -o %t.false 2>&1 | FileCheck %s --check-prefix=NORECORD
// NORECORD: note: no record of 'kernel__systolic_kernel': gemm-opt failed (exit 1): {{.*}}
// NORECORD: systolic-cc: error: gemm-opt (/bin/false) made no record of any of the 1 translated function(s), so nothing can be lowered
// RUN: not ls %t.false

// Records that cannot be read are an error before anything runs.
// RUN: not %systolic-cc --fp-reassociation --nest-records %t.nowhere/records.json %s -o %t.norec 2>&1 | FileCheck %s --check-prefix=NOFILE
// NOFILE: systolic-cc: cannot read {{.*}}records.json

#include <stdio.h>

#ifndef HOST_ONLY
void kernel(float A[restrict 4][3], float B[restrict 3][6], float C[restrict 4][6]) {
  for (int i = 0; i < 4; ++i)
    for (int j = 0; j < 6; ++j)
      for (int k = 0; k < 3; ++k)
        C[i][j] += A[i][k] * B[k][j];
}
#endif

int main(void) {
  double sum = 0;
  for (int i = 0; i < 7; ++i)
    sum += i;
#ifndef HOST_ONLY
  static float A[4][3], B[3][6], C[4][6];
  kernel(A, B, C);
  sum += C[0][0];
#endif
  printf("checksum %.1f\n", sum);
  return 0;
}
