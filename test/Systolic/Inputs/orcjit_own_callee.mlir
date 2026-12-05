// A function of the program's own that has the name and the type of the runtime's entry point
// of dynamic-strategy=orcjit-hetero, and a body: a call of the entry point would reach it in
// place of the runtime. lower_from_records_dynamic_orcjit.mlir appends it to its input.
func.func private @systolic_orcjit_hetero_gemm(%A: memref<?x?xf32>, %B: memref<?x?xf32>,
                                               %C: memref<?x?xf32>, %M: index, %N: index,
                                               %K: index, %t: memref<?xi8>) -> i32
    attributes {llvm.emit_c_interface} {
  %ran = arith.constant 0 : i32
  return %ran : i32
}
