# EXPERIMENTAL (branch feat/dynamic-orcjit-hetero): libsystolic_orcjit, the runtime of
# --systolic-lower-from-records="... dynamic-strategy=orcjit-hetero" (systolic_orcjit.h).
#
# A shared library that holds what it compiles with: the systolic passes, MLIR and LLVM's ORC
# JIT, linked in statically (LLVM is built with LLVM_ENABLE_PIC) and kept out of its dynamic
# symbol table (--exclude-libs); it exports systolic_orcjit_* and the entry point
# _mlir_ciface_systolic_orcjit_hetero_gemm only. It does not link an FPGA runtime: the
# compiled code calls the one the program is linked with, found by name (dlsym), so a program
# links it with -rdynamic. Without MLIR's ExecutionEngine it is not built.
if(NOT TARGET MLIRExecutionEngine OR NOT TARGET mlir_c_runner_utils)
  message(WARNING "MLIRExecutionEngine / mlir_c_runner_utils not found in "
                  "this MLIR build: not building systolic_orcjit")
  return()
endif()

find_package(Threads REQUIRED)
llvm_map_components_to_libnames(SYSTOLIC_ORCJIT_LLVM_LIBS
  Core
  Support
  OrcJIT
  nativecodegen
  native
)

add_library(systolic_orcjit SHARED systolic_orcjit.cpp)
llvm_update_compile_flags(systolic_orcjit)
set_target_properties(systolic_orcjit PROPERTIES
  LIBRARY_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/lib
  CXX_VISIBILITY_PRESET hidden
  VISIBILITY_INLINES_HIDDEN ON
)
target_include_directories(systolic_orcjit PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(systolic_orcjit PRIVATE
  MLIRSystolic
  MLIRSystolicTransforms
  MLIRExecutionEngine
  MLIRExecutionEngineUtils
  MLIRBuiltinToLLVMIRTranslation
  MLIRLLVMToLLVMIRTranslation
  MLIRTargetLLVMIRExport
  MLIRParser
  MLIRPass
  MLIRIR
  MLIRSupport
  ${SYSTOLIC_ORCJIT_LLVM_LIBS}
  mlir_c_runner_utils
  ${CMAKE_DL_LIBS}
  Threads::Threads
)
target_link_options(systolic_orcjit PRIVATE "LINKER:--exclude-libs,ALL")
