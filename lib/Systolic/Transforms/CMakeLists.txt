# Two libraries, and one direction between them.
#
#   MLIRSystolicTransforms      The backend: the lowering of a GEMM to systolic.matmul_tile
#                               from its verified record (--systolic-lower-from-records), the
#                               steps every lowering shares, the plan and its schedule, the
#                               cost models, the FPGA lowerings and the pipelines.
#   MLIRSystolicLegacyFrontend  The recognizer of affine GEMM nests and the paths built on it
#                               (--affine-matmul-to-systolic), below. It links the backend.
#
# The sources of both stay in this directory (the frontend is set apart, not moved), so each
# target says PARTIAL_SOURCES_INTENDED: LLVM's check that a directory's one target lists
# every source in it does not apply, and a new file has to be added to one list by hand.
#
# The backend links nothing of the legacy frontend: tools/systolic-backend-link is an
# executable of the backend's passes alone, and fails to link when that stops being so.
add_mlir_dialect_library(MLIRSystolicTransforms
  PARTIAL_SOURCES_INTENDED
  MatmulTileLowering.cpp
  NestRecordChecks.cpp
  RecordDrivenLowering.cpp
  LowerFromRecords.cpp
  NestBinding.cpp
  NestRecordLowering.cpp
  BoostNoExceptions.cpp
  SystolicScheduling.cpp
  SystolicTilePlan.cpp
  SystolicOptimizer.cpp
  SystolicMaterializeSchedulePass.cpp
  SystolicBinarySearchTileMatmulPass.cpp
  ConvertMatmulToSystolic.cpp
  ExpandPEArrayToMac.cpp
  TileMatmulForFpga.cpp
  Conv2DToFpga.cpp
  CostModel.cpp
  CostModelV2.cpp
  DeclareFpgaFleet.cpp
  DeviceConfig.cpp
  SystolicCostAnalysisPass.cpp
  SystolicSelectDevicePass.cpp
  SystolicTileMatmulPass.cpp
  SystolicScheduleOverlapPass.cpp
  SystolicPipelines.cpp

  ADDITIONAL_HEADER_DIRS
  ${PROJECT_SOURCE_DIR}/include/Systolic

  DEPENDS
  MLIRSystolicOpsIncGen

  LINK_LIBS PUBLIC
  MLIRSystolic
  MLIRAffineDialect
  MLIRAffineAnalysis
  MLIRAffineUtils
  MLIRLinalgDialect
  MLIRSCFDialect
  MLIRTensorDialect
  MLIRArithDialect
  MLIRMemRefDialect
  MLIRBufferizationDialect
  MLIRLLVMDialect
  MLIRPass
  MLIRParser
  MLIRTransformUtils

  # SystolicPipelines.cpp: bufferization + conversion to the LLVM dialect.
  MLIRBufferizationTransforms
  MLIRBufferizationPipelines
  MLIRBufferizationToMemRef
  MLIRFuncTransforms
  MLIRTensorTransforms
  MLIRMemRefTransforms
  MLIRControlFlowDialect
  MLIRMemRefToLLVM
  MLIRArithToLLVM
  MLIRIndexToLLVM
  MLIRFuncToLLVM
  MLIRAffineToStandard
  MLIRSCFToControlFlow
  MLIRControlFlowToLLVM
  MLIRReconcileUnrealizedCasts
)

add_mlir_dialect_library(MLIRSystolicLegacyFrontend
  PARTIAL_SOURCES_INTENDED
  AffineMatmulToSystolic.cpp
  GeneralizedMatmulToSystolic.cpp
  AffineMatmulAnalysis.cpp
  NestRecordGate.cpp
  AffineMatmulPartitioning.cpp
  GeneralAffineMatmul.cpp
  KernelCosetLowering.cpp
  RankPartitionExactInclusion.cpp
  RankPartitionRecognizedMacAdapter.cpp
  RankPartitionDeviceJobLowering.cpp
  TestAffineMatmulDiscovery.cpp
  IntegerLattice.cpp
  TestIntegerLattice.cpp
  LegacyFrontendPasses.cpp

  ADDITIONAL_HEADER_DIRS
  ${PROJECT_SOURCE_DIR}/include/Systolic

  DEPENDS
  MLIRSystolicOpsIncGen

  LINK_LIBS PUBLIC
  MLIRSystolicTransforms
  MLIRSystolic
  MLIRAffineDialect
  MLIRAffineAnalysis
  MLIRAffineUtils
  MLIRPresburger
  MLIRSCFDialect
  MLIRTensorDialect
  MLIRArithDialect
  MLIRMemRefDialect
  MLIRBufferizationDialect
  MLIRPass
)
