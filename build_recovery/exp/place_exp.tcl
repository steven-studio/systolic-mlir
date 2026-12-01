# Placement-only congestion comparison on the s4_fix1 opt checkpoint.
set DCP $::env(HOME)/work/vivado/tile_pipelined/systolic_dma_v1_k8_512_k4_512_1x8x8_3x4x4_s4_fix1/systolic_dma.runs/impl_1/systolic_dma_top_opt.dcp
set HOLD $::env(HOME)/work/systolic-mlir/rtl/multi_200t/tile_pipelined/dma/hold_margin.tcl
set_param general.maxThreads 8
set first 1
foreach d $::argv {
    open_checkpoint $DCP
    if {$first} {
        report_utilization -hierarchical -hierarchical_depth 3 -file util_hier.rpt
        set first 0
    }
    source $HOLD
    set t0 [clock seconds]
    place_design -directive $d
    puts "EXP $d place_seconds=[expr {[clock seconds]-$t0}]"
    report_design_analysis -congestion -file cong_$d.rpt
    report_timing_summary -max_paths 5 -file timing_$d.rpt
    close_design
}
