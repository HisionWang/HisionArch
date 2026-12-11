# XC7K325T V2.1 DDR provider. The MIG input follows the board's validated
# tutorial, extended to all four x16 devices and a 64-bit AXI interface.
proc ::hision::validate_board_memory {cfg} {
    # Check propagated values after validate_bd_design. In particular, a plain
    # xlconstant can otherwise leave an unused auxiliary reset active-low.
    foreach entry {{reset_mig 0} {reset_ui 1} {reset_fabric 0} {reset_cdc_ui 0}} {
        lassign $entry name ext_high
        set cell [get_bd_cells $name]
        foreach setting [list [list C_EXT_RESET_HIGH $ext_high] {C_AUX_RESET_HIGH 1}] {
            lassign $setting property expected
            set actual [get_property CONFIG.$property $cell]
            if {$actual ne $expected} {
                error "$name $property propagated to '$actual', expected $expected; reset would not behave as wired"
            }
        }
    }
    set ui_hz [get_property CONFIG.FREQ_HZ [get_bd_pins memory/ui_clk]]
    if {$ui_hz ne [dict get $cfg mig_ui_clock_hz]} {
        error "MIG UI frequency $ui_hz differs from target [dict get $cfg mig_ui_clock_hz]"
    }
    foreach interface {memory_cdc/S_AXI memory_cdc/M_AXI memory/S_AXI} {
        set object [get_bd_intf_pins $interface]
        foreach setting {{ID_WIDTH 5} {ADDR_WIDTH 31} {DATA_WIDTH 64}} {
            lassign $setting property expected
            set actual [get_property CONFIG.$property $object]
            if {$actual ne $expected} {
                error "$interface $property propagated to '$actual', expected $expected"
            }
        }
    }
    foreach setting {{ID_WIDTH 5} {ADDR_WIDTH 31} {DATA_WIDTH 64} {ACLK_ASYNC 1}} {
        lassign $setting property expected
        set actual [get_property CONFIG.$property [get_bd_cells memory_cdc]]
        if {$actual ne $expected} {
            error "memory_cdc $property propagated to '$actual', expected $expected"
        }
    }
}

proc ::hision::create_memory {cfg} {
    set mig_prj [target_path $cfg [dict get $cfg mig_prj]]
    if {![file isfile $mig_prj]} { error "Missing board MIG configuration: $mig_prj" }
    if {[dict get $cfg ddr_bytes] != 0x80000000 || [dict get $cfg ddr_data_width] != 64} {
        error "This board provider requires the complete 64-bit, 2 GiB DDR rank"
    }

    # The MIG's two inputs use No Buffer. Only the Clock Wizard receives the
    # external differential pair; it owns the IBUFDS and input timing metadata.
    set clocks [ip clk_wiz clocks]
    set_property -dict [list \
        CONFIG.PRIM_SOURCE Differential_clock_capable_pin \
        CONFIG.PRIM_IN_FREQ [expr {[dict get $cfg input_clock_hz]/1000000.0}] \
        CONFIG.CLKOUT1_REQUESTED_OUT_FREQ 100.000 \
        CONFIG.CLKOUT2_USED true CONFIG.CLKOUT2_REQUESTED_OUT_FREQ 200.000 \
        CONFIG.CLKOUT3_USED true \
        CONFIG.CLKOUT3_REQUESTED_OUT_FREQ [expr {[dict get $cfg axi_clock_hz]/1000000.0}] \
        CONFIG.USE_LOCKED true CONFIG.USE_RESET false] $clocks
    # Interface name "sys" produces wrapper ports sys_clk_p and sys_clk_n.
    set input_clock [create_bd_intf_port -mode Slave \
        -vlnv xilinx.com:interface:diff_clock_rtl:1.0 sys]
    set_property CONFIG.FREQ_HZ [dict get $cfg input_clock_hz] $input_clock
    connect_bd_intf_net $input_clock [get_bd_intf_pins clocks/CLK_IN1_D]
    set resetn [create_bd_port -dir I -type rst resetn]
    set_property CONFIG.POLARITY ACTIVE_LOW $resetn
    # Keep the clock generator running during a push-button reset. Stopping
    # these clocks would prevent proc_sys_reset from sampling a warm reset.

    ip xlconstant board_zero
    set_property -dict [list CONFIG.CONST_WIDTH 1 CONFIG.CONST_VAL 0] [get_bd_cells board_zero]
    ip xlconstant board_one
    set_property -dict [list CONFIG.CONST_WIDTH 1 CONFIG.CONST_VAL 1] [get_bd_cells board_one]

    # Release the MIG's active-low sys_rst only after its 100 MHz input clock
    # is locked and the reset synchronizer has observed a complete reset pulse.
    set rst_mig [ip proc_sys_reset reset_mig]
    # A plain constant has no reset-polarity metadata. Set the unused auxiliary
    # input to ACTIVE_HIGH so tying it to zero cannot hold reset.
    set_property CONFIG.C_AUX_RESET_HIGH 1 $rst_mig
    # Reset polarity is propagated from the source: both C_EXT_RESET_HIGH and
    # the ext_reset_in pin's POLARITY are read-only in current Vivado versions.
    connect_bd_net $resetn [get_bd_pins reset_mig/ext_reset_in]
    net [get_bd_pins clocks/clk_out1] reset_mig/slowest_sync_clk
    net [get_bd_pins clocks/locked] reset_mig/dcm_locked
    net [get_bd_pins board_zero/dout] reset_mig/aux_reset_in reset_mig/mb_debug_sys_rst

    set mig [ip mig_7series memory]
    set_property CONFIG.XML_INPUT_FILE $mig_prj $mig
    net [get_bd_pins clocks/clk_out1] memory/sys_clk_i
    net [get_bd_pins clocks/clk_out2] memory/clk_ref_i
    net [get_bd_pins reset_mig/peripheral_aresetn] memory/sys_rst
    set physical [single [get_bd_intf_pins -of_objects $mig -filter {MODE == Master && VLNV =~ *:ddrx*:*}] {MIG DDR interface}]
    set ddr_port [create_bd_intf_port -mode Master -vlnv [get_property VLNV $physical] DDR3]
    connect_bd_intf_net $ddr_port $physical
    # Native maintenance pins are hidden by some AXI-mode MIG BD interfaces.
    # Connect them explicitly only when exposed by the selected MIG version.
    foreach signal {app_sr_req app_ref_req app_zq_req} {
        if {[llength [get_bd_pins -quiet memory/$signal]]} {
            net [get_bd_pins board_zero/dout] memory/$signal
        }
    }
    # Dynamic calibration adjustment is unused; not all MIG versions expose it.
    foreach signal {calib_tap_load calib_tap_load_done} {
        if {[llength [get_bd_pins -quiet memory/$signal]]} {
            net [get_bd_pins board_zero/dout] memory/$signal
        }
    }
    foreach entry {{calib_tap_addr 7} {calib_tap_val 8}} {
        lassign $entry signal width
        if {[llength [get_bd_pins -quiet memory/$signal]]} {
            set constant [ip xlconstant zero_$signal]
            set_property -dict [list CONFIG.CONST_WIDTH $width CONFIG.CONST_VAL 0] $constant
            net [get_bd_pins zero_$signal/dout] memory/$signal
        }
    }

    # This reset belongs to the MIG AXI shim and MUST NOT depend on calibration:
    # waiting for init_calib_complete here can deadlock controller bring-up.
    set rst_ui [ip proc_sys_reset reset_ui]
    set_property CONFIG.C_AUX_RESET_HIGH 1 $rst_ui
    net [get_bd_pins memory/ui_clk] reset_ui/slowest_sync_clk
    net [get_bd_pins memory/ui_clk_sync_rst] reset_ui/ext_reset_in
    net [get_bd_pins board_one/dout] reset_ui/dcm_locked
    net [get_bd_pins board_zero/dout] reset_ui/aux_reset_in reset_ui/mb_debug_sys_rst
    net [get_bd_pins reset_ui/peripheral_aresetn] memory/aresetn

    set guard_file [target_path $cfg hision_ddr_guard.sv]
    add_files -norecurse $guard_file
    # Vivado BD module references require a Verilog/VHDL top. This module uses
    # Verilog-2001 syntax despite its .sv extension.
    set_property file_type Verilog [get_files $guard_file]
    update_compile_order -fileset sources_1
    create_bd_cell -type module -reference hision_ddr_guard ddr_guard
    net [get_bd_pins memory/ui_clk] ddr_guard/ui_clk
    net [get_bd_pins clocks/clk_out3] ddr_guard/cpu_clk
    net [get_bd_pins reset_mig/peripheral_aresetn] ddr_guard/board_resetn
    net [get_bd_pins memory/ui_clk_sync_rst] ddr_guard/ui_reset
    net [get_bd_pins memory/init_calib_complete] ddr_guard/calibrated_ui

    # The same fault request resets the complete slow fabric and both sides of
    # the CDC. Each domain releases reset synchronously with its own clock.
    foreach entry {{reset_fabric clocks/clk_out3} {reset_cdc_ui memory/ui_clk}} {
        lassign $entry name clock_pin
        set rst [ip proc_sys_reset $name]
        set_property CONFIG.C_AUX_RESET_HIGH 1 $rst
        net [get_bd_pins $clock_pin] $name/slowest_sync_clk
        net [get_bd_pins reset_mig/peripheral_aresetn] $name/ext_reset_in
        net [get_bd_pins ddr_guard/fault_request] $name/aux_reset_in
        net [get_bd_pins clocks/locked] $name/dcm_locked
        net [get_bd_pins board_zero/dout] $name/mb_debug_sys_rst
    }
    net [get_bd_pins reset_fabric/peripheral_aresetn] ddr_guard/cpu_resetn

    set cdc [ip axi_clock_converter memory_cdc]
    # The two-master matrix adds one routing bit to the CPU's four AXI ID bits.
    set_property -dict [list CONFIG.PROTOCOL AXI4 CONFIG.DATA_WIDTH 64 \
        CONFIG.ADDR_WIDTH 31 CONFIG.ID_WIDTH 5 CONFIG.ACLK_ASYNC 1 \
        CONFIG.SYNCHRONIZATION_STAGES 3] $cdc
    intf memory_cdc/M_AXI memory/S_AXI
    net [get_bd_pins clocks/clk_out3] memory_cdc/s_axi_aclk
    net [get_bd_pins memory/ui_clk] memory_cdc/m_axi_aclk
    net [get_bd_pins reset_fabric/peripheral_aresetn] memory_cdc/s_axi_aresetn
    net [get_bd_pins reset_cdc_ui/peripheral_aresetn] memory_cdc/m_axi_aresetn

    set ui_hz [get_property CONFIG.FREQ_HZ [get_bd_pins memory/ui_clk]]
    if {$ui_hz ne [dict get $cfg mig_ui_clock_hz]} {
        error "MIG UI frequency $ui_hz differs from board target [dict get $cfg mig_ui_clock_hz]"
    }
    return [dict create \
        axi memory_cdc/S_AXI \
        clk clocks/clk_out3 \
        aresetn reset_fabric/peripheral_aresetn \
        calibrated ddr_guard/calibrated_cpu \
        validation_proc ::hision::validate_board_memory \
        segment [single [get_bd_addr_segs -of_objects [get_bd_intf_pins memory/S_AXI]] {MIG DDR segment}]]
}
