# Implementation only; registered with USED_IN_SYNTHESIS=false and LATE order.
# AD12/AD11 are MRCC inputs in X1Y1. The DDR MIG fixes its MMCM and PLL
# in that region, so Clock Wizard uses another CMT in the same column.
# BACKBONE keeps this input on dedicated clock routing across CMT regions.
set_property CLOCK_DEDICATED_ROUTE BACKBONE \
    [get_nets {hision_soc_i/clocks/inst/clk_in1_hision_soc_clocks_0}]
