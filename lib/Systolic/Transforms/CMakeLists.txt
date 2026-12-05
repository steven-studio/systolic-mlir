# One library, the backend: the lowering of a GEMM to systolic.matmul_tile from its verified
# record (--systolic-lower-from-records), the steps every lowering shares, the plan and its
# schedule, the cost models, the FPGA lowerings and the pipelines.
#
# It holds no recognizer. Which loop nest is a GEMM is said and proved outside this project,
# by gemm-opt of gemm-opt-mlir, whose records and hand-off the lowering reads. The recognizer
# of affine GEMM nests this directory had (the legacy frontend, a library of its own) is
# gone; test/Systolic/architecture_layering.mlir fails when a file names it again.
add_mlir_dialect_library(MLIRSystolicTransforms
  MatmulTileLowering.cpp
  NestRecordChecks.cpp
  RecordDrivenLowering.cpp
  LowerFromRecords.cpp
  FrontendHandoff.cpp
  NestBinding.cpp
  NestRecordLowering.cpp
  DynamicExtentLowering.cpp
  DynamicGemmJit.cpp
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
