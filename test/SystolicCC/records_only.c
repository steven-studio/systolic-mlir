// REQUIRES: cfront-clang, gemm-opt
//
// systolic-cc from records made beforehand (--nest-records). This project runs no
// recognizer, for it has none: the one lowering there is, --systolic-lower-from-records,
// offloads a loop nest only from its verified record (Inputs/records_only.json: what the
// recognizer outside this project says of this file's functions as the front end translates
// them: as `gemm-opt` writes it, Inputs/README.md; every pair of roots authorized, 64-bit
// index) and only where gemm-opt's
// systolic target hands the nest off, which the driver asks of those records
// (15-handoff.txt). The program behaves as the same file compiled by clang alone. Software
// runtime model (NOT the FPGA).
//
// --records-only is given here, as it was when this was one of two pipelines: it is accepted,
// says so with --explain, and changes nothing (pipeline.c is the same driver without it, and
// with gemm-opt making the records).
// RUN: %systolic-cc --fp-reassociation --verify --explain --records-only --nest-records %S/Inputs/records_only.json %s -o %t 2>&1 | FileCheck %s --check-prefix=PLAN
// PLAN: note: --records-only is accepted and changes nothing: lowering from records is the one pipeline there is
// PLAN: note: 'matmul' is offloaded: 10 systolic tile invocation(s) on the 1x8x8 + 3x4x4 fleet
// PLAN: note: 'product' is offloaded: {{[0-9]+}} systolic tile invocation(s)
// PLAN: note: 'may_alias' stays on the host
// PLAN: (2 function(s) offloaded, runtime: software model, NOT the FPGA
// RUN: %t > %t.out 2> %t.err
// RUN: FileCheck %s --check-prefix=VERIFY --input-file=%t.err
// VERIFY: matmul ({{.*}}): verified: 256 elements equal the CPU reference (bitwise)
// VERIFY: product ({{.*}}): verified: 240 elements equal the CPU reference (bitwise)
// RUN: %host-cc -std=c11 %s -o %t.cpu
// RUN: %t.cpu > %t.cpu.out
// RUN: grep -v '^\[systolic-cc\]' %t.out | diff %t.cpu.out -
//
// The one lowering there is reads records and the hand-off, and runs no recognizer: once on
// the whole program, once on the offloaded functions. The records are the file given, so
// gemm-opt runs once, for the hand-off. Why a nest stays is the lowering's own reason (here
// the alias gate: the arguments are not restrict, and the hand-off accepts the nest all the
// same, since that gate is the lowering's).
// RUN: grep -c "systolic-lower-from-records=.*nest-records=.*handoff=" %t.systolic/commands.txt | FileCheck %s --check-prefix=TWICE
// TWICE: 2
// RUN: grep -c "gemm-opt" %t.systolic/commands.txt | FileCheck %s --check-prefix=ONCE
// ONCE: 1
// RUN: grep -c "gemm-opt.* --target=systolic --records=.*records_only.json" %t.systolic/commands.txt | FileCheck %s --check-prefix=ONCE
// RUN: FileCheck %s --check-prefix=HANDOFF --input-file=%t.systolic/15-handoff.txt
// HANDOFF: nest 0 of matmul__systolic_kernel: target systolic: accepted
// HANDOFF: nest 0 of may_alias__systolic_kernel: target systolic: accepted
// HANDOFF: // 3 accepted, 0 refused
// RUN: FileCheck %s --check-prefix=REMARKS --input-file=%t.systolic/20-remarks.txt
// REMARKS: remark: GEMM 16x16x16 of nest 0 of matmul__systolic_kernel lowered from its record as 10 exact region(s) (formulas:
// REMARKS: remark: GEMM not lowered from its record: nest 0 of may_alias__systolic_kernel: A may overlap C

#include <stdio.h>

void matmul(float A[restrict 16][16], float B[restrict 16][16], float C[restrict 16][16]) {
  for (int i = 0; i < 16; ++i)
    for (int j = 0; j < 16; ++j)
      for (int k = 0; k < 16; ++k)
        C[i][j] += A[i][k] * B[k][j];
}

// Loops k, i, j, sizes that do not divide the arrays, and K = 40 above the arrays' K.
void product(float A[restrict 20][40], float B[restrict 40][12], float C[restrict 20][12]) {
  for (int k = 0; k < 40; ++k)
    for (int i = 0; i < 20; ++i)
      for (int j = 0; j < 12; ++j)
        C[i][j] += A[i][k] * B[k][j];
}

// The same GEMM with arguments that may overlap: its record is verified under the
// separation the record assumed, and the lowering's own alias gate refuses it.
void may_alias(float A[16][16], float B[16][16], float C[16][16]) {
  for (int i = 0; i < 16; ++i)
    for (int j = 0; j < 16; ++j)
      for (int k = 0; k < 16; ++k)
        C[i][j] += A[i][k] * B[k][j];
}

static float a[16][16], b[16][16], c[16][16], d[16][16];
static float p[20][40], q[40][12], r[20][12];

int main(void) {
  for (int i = 0; i < 16; ++i)
    for (int j = 0; j < 16; ++j) {
      a[i][j] = (float)((i * 7 + j * 3) % 11) - 5.0f;
      b[i][j] = (float)((i * 5 + j * 2) % 13) - 6.0f;
    }
  for (int i = 0; i < 20; ++i)
    for (int k = 0; k < 40; ++k)
      p[i][k] = (float)((i + 3 * k) % 9) - 4.0f;
  for (int k = 0; k < 40; ++k)
    for (int j = 0; j < 12; ++j)
      q[k][j] = (float)((2 * k + j) % 7) - 3.0f;
  matmul(a, b, c);
  product(p, q, r);
  may_alias(a, b, d);
  float s = 0.0f, t = 0.0f, u = 0.0f;
  for (int i = 0; i < 16; ++i)
    for (int j = 0; j < 16; ++j) {
      s += c[i][j] * (float)(i + 1);
      u += d[i][j] * (float)(j + 1);
    }
  for (int i = 0; i < 20; ++i)
    for (int j = 0; j < 12; ++j)
      t += r[i][j] * (float)(j + 1);
  printf("matmul %.1f product %.1f may_alias %.1f\n", s, t, u);
  return 0;
}
