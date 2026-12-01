module {
  llvm.func @fpga_matmul_tiled_auto_scheduled(i32, i32, i32, !llvm.ptr, !llvm.ptr, !llvm.ptr, i32, i32, i32) -> i32
  func.func @cosmic_matrix_blaster__systolic_kernel(%arg0: memref<?x16xf32> {llvm.noalias}, %arg1: memref<?x16xf32> {llvm.noalias}, %arg2: memref<?x16xf32> {llvm.noalias}) {
    %alloca = memref.alloca() : memref<128xf32>
    %alloca_0 = memref.alloca() : memref<128xf32>
    %alloca_1 = memref.alloca() : memref<64xf32>
    %subview = memref.subview %arg0[0, 0] [16, 16] [1, 1] : memref<?x16xf32> to memref<16x16xf32, strided<[16, 1]>>
    %0 = bufferization.to_tensor %subview restrict : memref<16x16xf32, strided<[16, 1]>> to tensor<16x16xf32>
    %subview_2 = memref.subview %arg1[0, 0] [16, 16] [1, 1] : memref<?x16xf32> to memref<16x16xf32, strided<[16, 1]>>
    %1 = bufferization.to_tensor %subview_2 restrict : memref<16x16xf32, strided<[16, 1]>> to tensor<16x16xf32>
    %subview_3 = memref.subview %arg2[0, 0] [16, 16] [1, 1] : memref<?x16xf32> to memref<16x16xf32, strided<[16, 1]>>
    %2 = bufferization.to_tensor %subview_3 restrict writable : memref<16x16xf32, strided<[16, 1]>> to tensor<16x16xf32>
    %subview_4 = memref.subview %subview_3[0, 0] [8, 8] [1, 1] : memref<16x16xf32, strided<[16, 1]>> to memref<8x8xf32, strided<[16, 1]>>
    %reinterpret_cast = memref.reinterpret_cast %alloca_1 to offset: [0], sizes: [8, 8], strides: [8, 1] : memref<64xf32> to memref<8x8xf32>
    memref.copy %subview_4, %reinterpret_cast : memref<8x8xf32, strided<[16, 1]>> to memref<8x8xf32>
    %intptr = memref.extract_aligned_pointer_as_index %reinterpret_cast : memref<8x8xf32> -> index
    %3 = arith.index_cast %intptr : index to i64
    %4 = llvm.inttoptr %3 : i64 to !llvm.ptr
    %subview_5 = memref.subview %subview[0, 0] [8, 16] [1, 1] : memref<16x16xf32, strided<[16, 1]>> to memref<8x16xf32, strided<[16, 1]>>
    %reinterpret_cast_6 = memref.reinterpret_cast %alloca to offset: [0], sizes: [8, 16], strides: [16, 1] : memref<128xf32> to memref<8x16xf32>
    memref.copy %subview_5, %reinterpret_cast_6 : memref<8x16xf32, strided<[16, 1]>> to memref<8x16xf32>
    %intptr_7 = memref.extract_aligned_pointer_as_index %reinterpret_cast_6 : memref<8x16xf32> -> index
    %5 = arith.index_cast %intptr_7 : index to i64
    %6 = llvm.inttoptr %5 : i64 to !llvm.ptr
    %subview_8 = memref.subview %subview_2[0, 0] [16, 8] [1, 1] : memref<16x16xf32, strided<[16, 1]>> to memref<16x8xf32, strided<[16, 1]>>
    %reinterpret_cast_9 = memref.reinterpret_cast %alloca_0 to offset: [0], sizes: [16, 8], strides: [8, 1] : memref<128xf32> to memref<16x8xf32>
    memref.copy %subview_8, %reinterpret_cast_9 : memref<16x8xf32, strided<[16, 1]>> to memref<16x8xf32>
    %intptr_10 = memref.extract_aligned_pointer_as_index %reinterpret_cast_9 : memref<16x8xf32> -> index
    %7 = arith.index_cast %intptr_10 : index to i64
    %8 = llvm.inttoptr %7 : i64 to !llvm.ptr
    %c8_i32 = arith.constant 8 : i32
    %c16_i32 = arith.constant 16 : i32
    %c8_i32_11 = arith.constant 8 : i32
    %c0_i32 = arith.constant 0 : i32
    %c0_i32_12 = arith.constant 0 : i32
    %c125_i32 = arith.constant 125 : i32
    %9 = llvm.call @fpga_matmul_tiled_auto_scheduled(%c8_i32, %c16_i32, %c8_i32_11, %6, %8, %4, %c0_i32, %c0_i32_12, %c125_i32) : (i32, i32, i32, !llvm.ptr, !llvm.ptr, !llvm.ptr, i32, i32, i32) -> i32
    memref.copy %reinterpret_cast, %subview_4 : memref<8x8xf32> to memref<8x8xf32, strided<[16, 1]>>
    %10 = bufferization.to_tensor %subview_3 restrict writable : memref<16x16xf32, strided<[16, 1]>> to tensor<16x16xf32>
    %subview_13 = memref.subview %subview_3[0, 8] [8, 8] [1, 1] : memref<16x16xf32, strided<[16, 1]>> to memref<8x8xf32, strided<[16, 1], offset: 8>>
    %reinterpret_cast_14 = memref.reinterpret_cast %alloca_1 to offset: [0], sizes: [8, 8], strides: [8, 1] : memref<64xf32> to memref<8x8xf32>
    memref.copy %subview_13, %reinterpret_cast_14 : memref<8x8xf32, strided<[16, 1], offset: 8>> to memref<8x8xf32>
    %intptr_15 = memref.extract_aligned_pointer_as_index %reinterpret_cast_14 : memref<8x8xf32> -> index
    %11 = arith.index_cast %intptr_15 : index to i64
    %12 = llvm.inttoptr %11 : i64 to !llvm.ptr
    %subview_16 = memref.subview %subview[0, 0] [8, 16] [1, 1] : memref<16x16xf32, strided<[16, 1]>> to memref<8x16xf32, strided<[16, 1]>>
    %reinterpret_cast_17 = memref.reinterpret_cast %alloca to offset: [0], sizes: [8, 16], strides: [16, 1] : memref<128xf32> to memref<8x16xf32>
    memref.copy %subview_16, %reinterpret_cast_17 : memref<8x16xf32, strided<[16, 1]>> to memref<8x16xf32>
    %intptr_18 = memref.extract_aligned_pointer_as_index %reinterpret_cast_17 : memref<8x16xf32> -> index
    %13 = arith.index_cast %intptr_18 : index to i64
    %14 = llvm.inttoptr %13 : i64 to !llvm.ptr
    %subview_19 = memref.subview %subview_2[0, 8] [16, 8] [1, 1] : memref<16x16xf32, strided<[16, 1]>> to memref<16x8xf32, strided<[16, 1], offset: 8>>
    %reinterpret_cast_20 = memref.reinterpret_cast %alloca_0 to offset: [0], sizes: [16, 8], strides: [8, 1] : memref<128xf32> to memref<16x8xf32>
    memref.copy %subview_19, %reinterpret_cast_20 : memref<16x8xf32, strided<[16, 1], offset: 8>> to memref<16x8xf32>
    %intptr_21 = memref.extract_aligned_pointer_as_index %reinterpret_cast_20 : memref<16x8xf32> -> index
    %15 = arith.index_cast %intptr_21 : index to i64
    %16 = llvm.inttoptr %15 : i64 to !llvm.ptr
    %c8_i32_22 = arith.constant 8 : i32
    %c16_i32_23 = arith.constant 16 : i32
    %c8_i32_24 = arith.constant 8 : i32
    %c0_i32_25 = arith.constant 0 : i32
    %c125_i32_26 = arith.constant 125 : i32
    %c125_i32_27 = arith.constant 125 : i32
    %17 = llvm.call @fpga_matmul_tiled_auto_scheduled(%c8_i32_22, %c16_i32_23, %c8_i32_24, %14, %16, %12, %c0_i32_25, %c125_i32_26, %c125_i32_27) : (i32, i32, i32, !llvm.ptr, !llvm.ptr, !llvm.ptr, i32, i32, i32) -> i32
    memref.copy %reinterpret_cast_14, %subview_13 : memref<8x8xf32> to memref<8x8xf32, strided<[16, 1], offset: 8>>
    %18 = bufferization.to_tensor %subview_3 restrict writable : memref<16x16xf32, strided<[16, 1]>> to tensor<16x16xf32>
    %subview_28 = memref.subview %subview_3[8, 0] [4, 4] [1, 1] : memref<16x16xf32, strided<[16, 1]>> to memref<4x4xf32, strided<[16, 1], offset: 128>>
    %reinterpret_cast_29 = memref.reinterpret_cast %alloca_1 to offset: [0], sizes: [4, 4], strides: [4, 1] : memref<64xf32> to memref<4x4xf32>
    memref.copy %subview_28, %reinterpret_cast_29 : memref<4x4xf32, strided<[16, 1], offset: 128>> to memref<4x4xf32>
    %intptr_30 = memref.extract_aligned_pointer_as_index %reinterpret_cast_29 : memref<4x4xf32> -> index
    %19 = arith.index_cast %intptr_30 : index to i64
    %20 = llvm.inttoptr %19 : i64 to !llvm.ptr
    %subview_31 = memref.subview %subview[8, 0] [4, 16] [1, 1] : memref<16x16xf32, strided<[16, 1]>> to memref<4x16xf32, strided<[16, 1], offset: 128>>
    %reinterpret_cast_32 = memref.reinterpret_cast %alloca to offset: [0], sizes: [4, 16], strides: [16, 1] : memref<128xf32> to memref<4x16xf32>
    memref.copy %subview_31, %reinterpret_cast_32 : memref<4x16xf32, strided<[16, 1], offset: 128>> to memref<4x16xf32>
    %intptr_33 = memref.extract_aligned_pointer_as_index %reinterpret_cast_32 : memref<4x16xf32> -> index
    %21 = arith.index_cast %intptr_33 : index to i64
    %22 = llvm.inttoptr %21 : i64 to !llvm.ptr
    %subview_34 = memref.subview %subview_2[0, 0] [16, 4] [1, 1] : memref<16x16xf32, strided<[16, 1]>> to memref<16x4xf32, strided<[16, 1]>>
    %reinterpret_cast_35 = memref.reinterpret_cast %alloca_0 to offset: [0], sizes: [16, 4], strides: [4, 1] : memref<128xf32> to memref<16x4xf32>
    memref.copy %subview_34, %reinterpret_cast_35 : memref<16x4xf32, strided<[16, 1]>> to memref<16x4xf32>
    %intptr_36 = memref.extract_aligned_pointer_as_index %reinterpret_cast_35 : memref<16x4xf32> -> index
    %23 = arith.index_cast %intptr_36 : index to i64
    %24 = llvm.inttoptr %23 : i64 to !llvm.ptr
    %c4_i32 = arith.constant 4 : i32
    %c16_i32_37 = arith.constant 16 : i32
    %c4_i32_38 = arith.constant 4 : i32
    %c1_i32 = arith.constant 1 : i32
    %c0_i32_39 = arith.constant 0 : i32
    %c117_i32 = arith.constant 117 : i32
    %25 = llvm.call @fpga_matmul_tiled_auto_scheduled(%c4_i32, %c16_i32_37, %c4_i32_38, %22, %24, %20, %c1_i32, %c0_i32_39, %c117_i32) : (i32, i32, i32, !llvm.ptr, !llvm.ptr, !llvm.ptr, i32, i32, i32) -> i32
    memref.copy %reinterpret_cast_29, %subview_28 : memref<4x4xf32> to memref<4x4xf32, strided<[16, 1], offset: 128>>
    %26 = bufferization.to_tensor %subview_3 restrict writable : memref<16x16xf32, strided<[16, 1]>> to tensor<16x16xf32>
    %subview_40 = memref.subview %subview_3[8, 4] [4, 4] [1, 1] : memref<16x16xf32, strided<[16, 1]>> to memref<4x4xf32, strided<[16, 1], offset: 132>>
    %reinterpret_cast_41 = memref.reinterpret_cast %alloca_1 to offset: [0], sizes: [4, 4], strides: [4, 1] : memref<64xf32> to memref<4x4xf32>
    memref.copy %subview_40, %reinterpret_cast_41 : memref<4x4xf32, strided<[16, 1], offset: 132>> to memref<4x4xf32>
    %intptr_42 = memref.extract_aligned_pointer_as_index %reinterpret_cast_41 : memref<4x4xf32> -> index
    %27 = arith.index_cast %intptr_42 : index to i64
    %28 = llvm.inttoptr %27 : i64 to !llvm.ptr
    %subview_43 = memref.subview %subview[8, 0] [4, 16] [1, 1] : memref<16x16xf32, strided<[16, 1]>> to memref<4x16xf32, strided<[16, 1], offset: 128>>
    %reinterpret_cast_44 = memref.reinterpret_cast %alloca to offset: [0], sizes: [4, 16], strides: [16, 1] : memref<128xf32> to memref<4x16xf32>
    memref.copy %subview_43, %reinterpret_cast_44 : memref<4x16xf32, strided<[16, 1], offset: 128>> to memref<4x16xf32>
    %intptr_45 = memref.extract_aligned_pointer_as_index %reinterpret_cast_44 : memref<4x16xf32> -> index
    %29 = arith.index_cast %intptr_45 : index to i64
    %30 = llvm.inttoptr %29 : i64 to !llvm.ptr
    %subview_46 = memref.subview %subview_2[0, 4] [16, 4] [1, 1] : memref<16x16xf32, strided<[16, 1]>> to memref<16x4xf32, strided<[16, 1], offset: 4>>
    %reinterpret_cast_47 = memref.reinterpret_cast %alloca_0 to offset: [0], sizes: [16, 4], strides: [4, 1] : memref<128xf32> to memref<16x4xf32>
    memref.copy %subview_46, %reinterpret_cast_47 : memref<16x4xf32, strided<[16, 1], offset: 4>> to memref<16x4xf32>
    %intptr_48 = memref.extract_aligned_pointer_as_index %reinterpret_cast_47 : memref<16x4xf32> -> index
    %31 = arith.index_cast %intptr_48 : index to i64
    %32 = llvm.inttoptr %31 : i64 to !llvm.ptr
    %c4_i32_49 = arith.constant 4 : i32
    %c16_i32_50 = arith.constant 16 : i32
    %c4_i32_51 = arith.constant 4 : i32
    %c2_i32 = arith.constant 2 : i32
    %c0_i32_52 = arith.constant 0 : i32
    %c117_i32_53 = arith.constant 117 : i32
    %33 = llvm.call @fpga_matmul_tiled_auto_scheduled(%c4_i32_49, %c16_i32_50, %c4_i32_51, %30, %32, %28, %c2_i32, %c0_i32_52, %c117_i32_53) : (i32, i32, i32, !llvm.ptr, !llvm.ptr, !llvm.ptr, i32, i32, i32) -> i32
    memref.copy %reinterpret_cast_41, %subview_40 : memref<4x4xf32> to memref<4x4xf32, strided<[16, 1], offset: 132>>
    %34 = bufferization.to_tensor %subview_3 restrict writable : memref<16x16xf32, strided<[16, 1]>> to tensor<16x16xf32>
    %subview_54 = memref.subview %subview_3[8, 8] [4, 4] [1, 1] : memref<16x16xf32, strided<[16, 1]>> to memref<4x4xf32, strided<[16, 1], offset: 136>>
    %reinterpret_cast_55 = memref.reinterpret_cast %alloca_1 to offset: [0], sizes: [4, 4], strides: [4, 1] : memref<64xf32> to memref<4x4xf32>
    memref.copy %subview_54, %reinterpret_cast_55 : memref<4x4xf32, strided<[16, 1], offset: 136>> to memref<4x4xf32>
    %intptr_56 = memref.extract_aligned_pointer_as_index %reinterpret_cast_55 : memref<4x4xf32> -> index
    %35 = arith.index_cast %intptr_56 : index to i64
    %36 = llvm.inttoptr %35 : i64 to !llvm.ptr
    %subview_57 = memref.subview %subview[8, 0] [4, 16] [1, 1] : memref<16x16xf32, strided<[16, 1]>> to memref<4x16xf32, strided<[16, 1], offset: 128>>
    %reinterpret_cast_58 = memref.reinterpret_cast %alloca to offset: [0], sizes: [4, 16], strides: [16, 1] : memref<128xf32> to memref<4x16xf32>
    memref.copy %subview_57, %reinterpret_cast_58 : memref<4x16xf32, strided<[16, 1], offset: 128>> to memref<4x16xf32>
    %intptr_59 = memref.extract_aligned_pointer_as_index %reinterpret_cast_58 : memref<4x16xf32> -> index
    %37 = arith.index_cast %intptr_59 : index to i64
    %38 = llvm.inttoptr %37 : i64 to !llvm.ptr
    %subview_60 = memref.subview %subview_2[0, 8] [16, 4] [1, 1] : memref<16x16xf32, strided<[16, 1]>> to memref<16x4xf32, strided<[16, 1], offset: 8>>
    %reinterpret_cast_61 = memref.reinterpret_cast %alloca_0 to offset: [0], sizes: [16, 4], strides: [4, 1] : memref<128xf32> to memref<16x4xf32>
    memref.copy %subview_60, %reinterpret_cast_61 : memref<16x4xf32, strided<[16, 1], offset: 8>> to memref<16x4xf32>
    %intptr_62 = memref.extract_aligned_pointer_as_index %reinterpret_cast_61 : memref<16x4xf32> -> index
    %39 = arith.index_cast %intptr_62 : index to i64
    %40 = llvm.inttoptr %39 : i64 to !llvm.ptr
    %c4_i32_63 = arith.constant 4 : i32
    %c16_i32_64 = arith.constant 16 : i32
    %c4_i32_65 = arith.constant 4 : i32
    %c3_i32 = arith.constant 3 : i32
    %c0_i32_66 = arith.constant 0 : i32
    %c117_i32_67 = arith.constant 117 : i32
    %41 = llvm.call @fpga_matmul_tiled_auto_scheduled(%c4_i32_63, %c16_i32_64, %c4_i32_65, %38, %40, %36, %c3_i32, %c0_i32_66, %c117_i32_67) : (i32, i32, i32, !llvm.ptr, !llvm.ptr, !llvm.ptr, i32, i32, i32) -> i32
    memref.copy %reinterpret_cast_55, %subview_54 : memref<4x4xf32> to memref<4x4xf32, strided<[16, 1], offset: 136>>
    %42 = bufferization.to_tensor %subview_3 restrict writable : memref<16x16xf32, strided<[16, 1]>> to tensor<16x16xf32>
    %subview_68 = memref.subview %subview_3[8, 12] [4, 4] [1, 1] : memref<16x16xf32, strided<[16, 1]>> to memref<4x4xf32, strided<[16, 1], offset: 140>>
    %reinterpret_cast_69 = memref.reinterpret_cast %alloca_1 to offset: [0], sizes: [4, 4], strides: [4, 1] : memref<64xf32> to memref<4x4xf32>
    memref.copy %subview_68, %reinterpret_cast_69 : memref<4x4xf32, strided<[16, 1], offset: 140>> to memref<4x4xf32>
    %intptr_70 = memref.extract_aligned_pointer_as_index %reinterpret_cast_69 : memref<4x4xf32> -> index
    %43 = arith.index_cast %intptr_70 : index to i64
    %44 = llvm.inttoptr %43 : i64 to !llvm.ptr
    %subview_71 = memref.subview %subview[8, 0] [4, 16] [1, 1] : memref<16x16xf32, strided<[16, 1]>> to memref<4x16xf32, strided<[16, 1], offset: 128>>
    %reinterpret_cast_72 = memref.reinterpret_cast %alloca to offset: [0], sizes: [4, 16], strides: [16, 1] : memref<128xf32> to memref<4x16xf32>
    memref.copy %subview_71, %reinterpret_cast_72 : memref<4x16xf32, strided<[16, 1], offset: 128>> to memref<4x16xf32>
    %intptr_73 = memref.extract_aligned_pointer_as_index %reinterpret_cast_72 : memref<4x16xf32> -> index
    %45 = arith.index_cast %intptr_73 : index to i64
    %46 = llvm.inttoptr %45 : i64 to !llvm.ptr
    %subview_74 = memref.subview %subview_2[0, 12] [16, 4] [1, 1] : memref<16x16xf32, strided<[16, 1]>> to memref<16x4xf32, strided<[16, 1], offset: 12>>
    %reinterpret_cast_75 = memref.reinterpret_cast %alloca_0 to offset: [0], sizes: [16, 4], strides: [4, 1] : memref<128xf32> to memref<16x4xf32>
    memref.copy %subview_74, %reinterpret_cast_75 : memref<16x4xf32, strided<[16, 1], offset: 12>> to memref<16x4xf32>
    %intptr_76 = memref.extract_aligned_pointer_as_index %reinterpret_cast_75 : memref<16x4xf32> -> index
    %47 = arith.index_cast %intptr_76 : index to i64
    %48 = llvm.inttoptr %47 : i64 to !llvm.ptr
    %c4_i32_77 = arith.constant 4 : i32
    %c16_i32_78 = arith.constant 16 : i32
    %c4_i32_79 = arith.constant 4 : i32
    %c1_i32_80 = arith.constant 1 : i32
    %c117_i32_81 = arith.constant 117 : i32
    %c117_i32_82 = arith.constant 117 : i32
    %49 = llvm.call @fpga_matmul_tiled_auto_scheduled(%c4_i32_77, %c16_i32_78, %c4_i32_79, %46, %48, %44, %c1_i32_80, %c117_i32_81, %c117_i32_82) : (i32, i32, i32, !llvm.ptr, !llvm.ptr, !llvm.ptr, i32, i32, i32) -> i32
    memref.copy %reinterpret_cast_69, %subview_68 : memref<4x4xf32> to memref<4x4xf32, strided<[16, 1], offset: 140>>
    %50 = bufferization.to_tensor %subview_3 restrict writable : memref<16x16xf32, strided<[16, 1]>> to tensor<16x16xf32>
    %subview_83 = memref.subview %subview_3[12, 0] [4, 4] [1, 1] : memref<16x16xf32, strided<[16, 1]>> to memref<4x4xf32, strided<[16, 1], offset: 192>>
    %reinterpret_cast_84 = memref.reinterpret_cast %alloca_1 to offset: [0], sizes: [4, 4], strides: [4, 1] : memref<64xf32> to memref<4x4xf32>
    memref.copy %subview_83, %reinterpret_cast_84 : memref<4x4xf32, strided<[16, 1], offset: 192>> to memref<4x4xf32>
    %intptr_85 = memref.extract_aligned_pointer_as_index %reinterpret_cast_84 : memref<4x4xf32> -> index
    %51 = arith.index_cast %intptr_85 : index to i64
    %52 = llvm.inttoptr %51 : i64 to !llvm.ptr
    %subview_86 = memref.subview %subview[12, 0] [4, 16] [1, 1] : memref<16x16xf32, strided<[16, 1]>> to memref<4x16xf32, strided<[16, 1], offset: 192>>
    %reinterpret_cast_87 = memref.reinterpret_cast %alloca to offset: [0], sizes: [4, 16], strides: [16, 1] : memref<128xf32> to memref<4x16xf32>
    memref.copy %subview_86, %reinterpret_cast_87 : memref<4x16xf32, strided<[16, 1], offset: 192>> to memref<4x16xf32>
    %intptr_88 = memref.extract_aligned_pointer_as_index %reinterpret_cast_87 : memref<4x16xf32> -> index
    %53 = arith.index_cast %intptr_88 : index to i64
    %54 = llvm.inttoptr %53 : i64 to !llvm.ptr
    %subview_89 = memref.subview %subview_2[0, 0] [16, 4] [1, 1] : memref<16x16xf32, strided<[16, 1]>> to memref<16x4xf32, strided<[16, 1]>>
    %reinterpret_cast_90 = memref.reinterpret_cast %alloca_0 to offset: [0], sizes: [16, 4], strides: [4, 1] : memref<128xf32> to memref<16x4xf32>
    memref.copy %subview_89, %reinterpret_cast_90 : memref<16x4xf32, strided<[16, 1]>> to memref<16x4xf32>
    %intptr_91 = memref.extract_aligned_pointer_as_index %reinterpret_cast_90 : memref<16x4xf32> -> index
    %55 = arith.index_cast %intptr_91 : index to i64
    %56 = llvm.inttoptr %55 : i64 to !llvm.ptr
    %c4_i32_92 = arith.constant 4 : i32
    %c16_i32_93 = arith.constant 16 : i32
    %c4_i32_94 = arith.constant 4 : i32
    %c2_i32_95 = arith.constant 2 : i32
    %c117_i32_96 = arith.constant 117 : i32
    %c117_i32_97 = arith.constant 117 : i32
    %57 = llvm.call @fpga_matmul_tiled_auto_scheduled(%c4_i32_92, %c16_i32_93, %c4_i32_94, %54, %56, %52, %c2_i32_95, %c117_i32_96, %c117_i32_97) : (i32, i32, i32, !llvm.ptr, !llvm.ptr, !llvm.ptr, i32, i32, i32) -> i32
    memref.copy %reinterpret_cast_84, %subview_83 : memref<4x4xf32> to memref<4x4xf32, strided<[16, 1], offset: 192>>
    %58 = bufferization.to_tensor %subview_3 restrict writable : memref<16x16xf32, strided<[16, 1]>> to tensor<16x16xf32>
    %subview_98 = memref.subview %subview_3[12, 4] [4, 4] [1, 1] : memref<16x16xf32, strided<[16, 1]>> to memref<4x4xf32, strided<[16, 1], offset: 196>>
    %reinterpret_cast_99 = memref.reinterpret_cast %alloca_1 to offset: [0], sizes: [4, 4], strides: [4, 1] : memref<64xf32> to memref<4x4xf32>
    memref.copy %subview_98, %reinterpret_cast_99 : memref<4x4xf32, strided<[16, 1], offset: 196>> to memref<4x4xf32>
    %intptr_100 = memref.extract_aligned_pointer_as_index %reinterpret_cast_99 : memref<4x4xf32> -> index
    %59 = arith.index_cast %intptr_100 : index to i64
    %60 = llvm.inttoptr %59 : i64 to !llvm.ptr
    %subview_101 = memref.subview %subview[12, 0] [4, 16] [1, 1] : memref<16x16xf32, strided<[16, 1]>> to memref<4x16xf32, strided<[16, 1], offset: 192>>
    %reinterpret_cast_102 = memref.reinterpret_cast %alloca to offset: [0], sizes: [4, 16], strides: [16, 1] : memref<128xf32> to memref<4x16xf32>
    memref.copy %subview_101, %reinterpret_cast_102 : memref<4x16xf32, strided<[16, 1], offset: 192>> to memref<4x16xf32>
    %intptr_103 = memref.extract_aligned_pointer_as_index %reinterpret_cast_102 : memref<4x16xf32> -> index
    %61 = arith.index_cast %intptr_103 : index to i64
    %62 = llvm.inttoptr %61 : i64 to !llvm.ptr
    %subview_104 = memref.subview %subview_2[0, 4] [16, 4] [1, 1] : memref<16x16xf32, strided<[16, 1]>> to memref<16x4xf32, strided<[16, 1], offset: 4>>
    %reinterpret_cast_105 = memref.reinterpret_cast %alloca_0 to offset: [0], sizes: [16, 4], strides: [4, 1] : memref<128xf32> to memref<16x4xf32>
    memref.copy %subview_104, %reinterpret_cast_105 : memref<16x4xf32, strided<[16, 1], offset: 4>> to memref<16x4xf32>
    %intptr_106 = memref.extract_aligned_pointer_as_index %reinterpret_cast_105 : memref<16x4xf32> -> index
    %63 = arith.index_cast %intptr_106 : index to i64
    %64 = llvm.inttoptr %63 : i64 to !llvm.ptr
    %c4_i32_107 = arith.constant 4 : i32
    %c16_i32_108 = arith.constant 16 : i32
    %c4_i32_109 = arith.constant 4 : i32
    %c3_i32_110 = arith.constant 3 : i32
    %c117_i32_111 = arith.constant 117 : i32
    %c117_i32_112 = arith.constant 117 : i32
    %65 = llvm.call @fpga_matmul_tiled_auto_scheduled(%c4_i32_107, %c16_i32_108, %c4_i32_109, %62, %64, %60, %c3_i32_110, %c117_i32_111, %c117_i32_112) : (i32, i32, i32, !llvm.ptr, !llvm.ptr, !llvm.ptr, i32, i32, i32) -> i32
    memref.copy %reinterpret_cast_99, %subview_98 : memref<4x4xf32> to memref<4x4xf32, strided<[16, 1], offset: 196>>
    %66 = bufferization.to_tensor %subview_3 restrict writable : memref<16x16xf32, strided<[16, 1]>> to tensor<16x16xf32>
    %subview_113 = memref.subview %subview_3[12, 8] [4, 4] [1, 1] : memref<16x16xf32, strided<[16, 1]>> to memref<4x4xf32, strided<[16, 1], offset: 200>>
    %reinterpret_cast_114 = memref.reinterpret_cast %alloca_1 to offset: [0], sizes: [4, 4], strides: [4, 1] : memref<64xf32> to memref<4x4xf32>
    memref.copy %subview_113, %reinterpret_cast_114 : memref<4x4xf32, strided<[16, 1], offset: 200>> to memref<4x4xf32>
    %intptr_115 = memref.extract_aligned_pointer_as_index %reinterpret_cast_114 : memref<4x4xf32> -> index
    %67 = arith.index_cast %intptr_115 : index to i64
    %68 = llvm.inttoptr %67 : i64 to !llvm.ptr
    %subview_116 = memref.subview %subview[12, 0] [4, 16] [1, 1] : memref<16x16xf32, strided<[16, 1]>> to memref<4x16xf32, strided<[16, 1], offset: 192>>
    %reinterpret_cast_117 = memref.reinterpret_cast %alloca to offset: [0], sizes: [4, 16], strides: [16, 1] : memref<128xf32> to memref<4x16xf32>
    memref.copy %subview_116, %reinterpret_cast_117 : memref<4x16xf32, strided<[16, 1], offset: 192>> to memref<4x16xf32>
    %intptr_118 = memref.extract_aligned_pointer_as_index %reinterpret_cast_117 : memref<4x16xf32> -> index
    %69 = arith.index_cast %intptr_118 : index to i64
    %70 = llvm.inttoptr %69 : i64 to !llvm.ptr
    %subview_119 = memref.subview %subview_2[0, 8] [16, 4] [1, 1] : memref<16x16xf32, strided<[16, 1]>> to memref<16x4xf32, strided<[16, 1], offset: 8>>
    %reinterpret_cast_120 = memref.reinterpret_cast %alloca_0 to offset: [0], sizes: [16, 4], strides: [4, 1] : memref<128xf32> to memref<16x4xf32>
    memref.copy %subview_119, %reinterpret_cast_120 : memref<16x4xf32, strided<[16, 1], offset: 8>> to memref<16x4xf32>
    %intptr_121 = memref.extract_aligned_pointer_as_index %reinterpret_cast_120 : memref<16x4xf32> -> index
    %71 = arith.index_cast %intptr_121 : index to i64
    %72 = llvm.inttoptr %71 : i64 to !llvm.ptr
    %c4_i32_122 = arith.constant 4 : i32
    %c16_i32_123 = arith.constant 16 : i32
    %c4_i32_124 = arith.constant 4 : i32
    %c1_i32_125 = arith.constant 1 : i32
    %c234_i32 = arith.constant 234 : i32
    %c117_i32_126 = arith.constant 117 : i32
    %73 = llvm.call @fpga_matmul_tiled_auto_scheduled(%c4_i32_122, %c16_i32_123, %c4_i32_124, %70, %72, %68, %c1_i32_125, %c234_i32, %c117_i32_126) : (i32, i32, i32, !llvm.ptr, !llvm.ptr, !llvm.ptr, i32, i32, i32) -> i32
    memref.copy %reinterpret_cast_114, %subview_113 : memref<4x4xf32> to memref<4x4xf32, strided<[16, 1], offset: 200>>
    %74 = bufferization.to_tensor %subview_3 restrict writable : memref<16x16xf32, strided<[16, 1]>> to tensor<16x16xf32>
    %subview_127 = memref.subview %subview_3[12, 12] [4, 4] [1, 1] : memref<16x16xf32, strided<[16, 1]>> to memref<4x4xf32, strided<[16, 1], offset: 204>>
    %reinterpret_cast_128 = memref.reinterpret_cast %alloca_1 to offset: [0], sizes: [4, 4], strides: [4, 1] : memref<64xf32> to memref<4x4xf32>
    memref.copy %subview_127, %reinterpret_cast_128 : memref<4x4xf32, strided<[16, 1], offset: 204>> to memref<4x4xf32>
    %intptr_129 = memref.extract_aligned_pointer_as_index %reinterpret_cast_128 : memref<4x4xf32> -> index
    %75 = arith.index_cast %intptr_129 : index to i64
    %76 = llvm.inttoptr %75 : i64 to !llvm.ptr
    %subview_130 = memref.subview %subview[12, 0] [4, 16] [1, 1] : memref<16x16xf32, strided<[16, 1]>> to memref<4x16xf32, strided<[16, 1], offset: 192>>
    %reinterpret_cast_131 = memref.reinterpret_cast %alloca to offset: [0], sizes: [4, 16], strides: [16, 1] : memref<128xf32> to memref<4x16xf32>
    memref.copy %subview_130, %reinterpret_cast_131 : memref<4x16xf32, strided<[16, 1], offset: 192>> to memref<4x16xf32>
    %intptr_132 = memref.extract_aligned_pointer_as_index %reinterpret_cast_131 : memref<4x16xf32> -> index
    %77 = arith.index_cast %intptr_132 : index to i64
    %78 = llvm.inttoptr %77 : i64 to !llvm.ptr
    %subview_133 = memref.subview %subview_2[0, 12] [16, 4] [1, 1] : memref<16x16xf32, strided<[16, 1]>> to memref<16x4xf32, strided<[16, 1], offset: 12>>
    %reinterpret_cast_134 = memref.reinterpret_cast %alloca_0 to offset: [0], sizes: [16, 4], strides: [4, 1] : memref<128xf32> to memref<16x4xf32>
    memref.copy %subview_133, %reinterpret_cast_134 : memref<16x4xf32, strided<[16, 1], offset: 12>> to memref<16x4xf32>
    %intptr_135 = memref.extract_aligned_pointer_as_index %reinterpret_cast_134 : memref<16x4xf32> -> index
    %79 = arith.index_cast %intptr_135 : index to i64
    %80 = llvm.inttoptr %79 : i64 to !llvm.ptr
    %c4_i32_136 = arith.constant 4 : i32
    %c16_i32_137 = arith.constant 16 : i32
    %c4_i32_138 = arith.constant 4 : i32
    %c2_i32_139 = arith.constant 2 : i32
    %c234_i32_140 = arith.constant 234 : i32
    %c117_i32_141 = arith.constant 117 : i32
    %81 = llvm.call @fpga_matmul_tiled_auto_scheduled(%c4_i32_136, %c16_i32_137, %c4_i32_138, %78, %80, %76, %c2_i32_139, %c234_i32_140, %c117_i32_141) : (i32, i32, i32, !llvm.ptr, !llvm.ptr, !llvm.ptr, i32, i32, i32) -> i32
    memref.copy %reinterpret_cast_128, %subview_127 : memref<4x4xf32> to memref<4x4xf32, strided<[16, 1], offset: 204>>
    %82 = bufferization.to_tensor %subview_3 restrict writable : memref<16x16xf32, strided<[16, 1]>> to tensor<16x16xf32>
    bufferization.materialize_in_destination %82 in restrict writable %subview_3 : (tensor<16x16xf32>, memref<16x16xf32, strided<[16, 1]>>) -> ()
    return
  }
}

