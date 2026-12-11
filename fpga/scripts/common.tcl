namespace eval hision {
    variable root [file normalize [file join [file dirname [info script]] ../..]]
}
proc ::hision::root {} { variable root; return $root }
proc ::hision::load_target {path} {
    set path [file normalize $path]
    if {![file isfile $path]} { error "Target config not found: $path" }
    set cfg [source $path]
    dict set cfg target_dir [file dirname $path]
    dict set cfg target_file $path
    return $cfg
}
proc ::hision::target_path {cfg value} {
    if {[file pathtype $value] eq "absolute"} { return $value }
    return [file normalize [file join [dict get $cfg target_dir] $value]]
}
proc ::hision::validate {cfg} {
    set missing {}
    foreach key {name part vivado_version axi_clock_hz ddr_bytes led_width led_active_low uart_baud xdc_files memory_provider_tcl} {
        if {![dict exists $cfg $key] || [dict get $cfg $key] eq {}} { lappend missing $key }
    }
    if {[llength $missing]} { error "Board configuration is incomplete: [join $missing {, }]. No FPGA part or board resources are assumed." }
    if {![regexp {^[a-zA-Z0-9][a-zA-Z0-9_.-]*$} [dict get $cfg name]]} { error "Use a target name starting with a letter/digit, followed by letters, digits, dots, underscores or hyphens" }
    foreach key {axi_clock_hz ddr_bytes led_width uart_baud} {
        set value [dict get $cfg $key]
        if {![string is wideinteger -strict $value] || $value <= 0} { error "$key must be a positive integer (hex accepted)" }
    }
    set bytes [dict get $cfg ddr_bytes]
    if {$bytes < 4096 || $bytes > 0x80000000 || ($bytes & ($bytes-1)) != 0} {
        error "V1 requires a power-of-two DDR aperture from 4 KiB to 2 GiB, based at 0x80000000"
    }
    if {[dict get $cfg led_width] > 32} { error "AXI GPIO supports at most 32 LEDs" }
    if {[dict get $cfg led_active_low] ni {0 1}} { error "led_active_low must be 0 or 1" }
    set constraints [dict get $cfg xdc_files]
    if {[dict exists $cfg implementation_xdc_files]} {
        lappend constraints {*}[dict get $cfg implementation_xdc_files]
    }
    foreach path [concat $constraints [list [dict get $cfg memory_provider_tcl]]] {
        if {![file isfile [target_path $cfg $path]]} { error "Board input does not exist: $path" }
    }
    if {[dict exists $cfg mig_prj] && [dict get $cfg mig_prj] ne {} && ![file isfile [target_path $cfg [dict get $cfg mig_prj]]]} {
        error "MIG configuration file not found"
    }
    if {[dict exists $cfg validation_script] && [dict get $cfg validation_script] ne {}} {
        set validator [target_path $cfg [dict get $cfg validation_script]]
        if {![file isfile $validator]} { error "Board validation script not found: $validator" }
        if {[catch {exec python3 $validator [dict get $cfg target_file]} result]} {
            error "Board-specific validation failed: $result"
        }
        puts $result
    }
    return $cfg
}
proc ::hision::load_map {} {
    set out [file join [root] build soc]
    # Consumers never regenerate shared inputs. Keep all three representations
    # consistent with base.json before using any of them.
    if {[catch {exec python3 [file join [root] scripts soc-config.py] --out $out --check} result]} {
        error "SoC address definitions are missing or stale; run make soc-config first.\n$result"
    }
    source [file join $out soc-map.tcl]
    return $::hision_map
}
proc ::hision::add_constraints {cfg} {
    foreach xdc [dict get $cfg xdc_files] {
        add_files -fileset constrs_1 [target_path $cfg $xdc]
    }
    if {[dict exists $cfg implementation_xdc_files]} {
        foreach xdc [dict get $cfg implementation_xdc_files] {
            set path [target_path $cfg $xdc]
            add_files -fileset constrs_1 $path
            set object [single [get_files $path] {implementation constraint file}]
            # IP-internal nets are available after linking the OOC checkpoints,
            # not while synthesizing the top-level black boxes.
            set_property USED_IN_SYNTHESIS false $object
            set_property USED_IN_IMPLEMENTATION true $object
            set_property PROCESSING_ORDER LATE $object
        }
    }
}
proc ::hision::project_signature {cfg map} {
    # BD configuration and its generating scripts are not tracked by Vivado's
    # NEEDS_REFRESH. RTL/XDC edits remain ordinary incremental Vivado inputs;
    # only changes to the imported RTL file set require project recreation.
    set inputs [list [dict get $cfg target_file] \
        [target_path $cfg [dict get $cfg memory_provider_tcl]]]
    foreach script {build_bd.tcl cpu_memories.tcl memory_mig7.tcl} {
        lappend inputs [file join [root] fpga scripts $script]
    }
    if {[dict exists $cfg mig_prj] && [dict get $cfg mig_prj] ne {}} {
        lappend inputs [target_path $cfg [dict get $cfg mig_prj]]
    }
    lappend inputs {*}[glob -nocomplain -directory [dict get $cfg target_dir] *.tcl *.prj]
    set sources [lsort [concat \
        [glob -nocomplain -directory [file join [root] build rtl soc] *.v] \
        [glob -nocomplain -directory [file join [root] hardware soc rtl] *.sv]]]
    return [exec python3 [file join [root] scripts fingerprint.py] \
        --value $cfg --value $map --value $sources {*}[lsort -unique $inputs]]
}
proc ::hision::ip {name instance} {
    # Resolve the IP present in this target's explicitly pinned Vivado release.
    set choices [lsort -dictionary [get_ipdefs -all -filter "VLNV =~ xilinx.com:ip:$name:*"]]
    if {![llength $choices]} { error "Required Vivado IP is unavailable: $name" }
    return [create_bd_cell -type ip -vlnv [lindex $choices end] $instance]
}
proc ::hision::net {driver args} {
    # Vivado collections carry object types. Tcl {*} expansion converts them
    # to path strings, which connect_bd_net does not resolve as pin objects.
    foreach pin $args { connect_bd_net $driver [get_bd_pins $pin] }
}
proc ::hision::intf {left right} {
    connect_bd_intf_net [get_bd_intf_pins $left] [get_bd_intf_pins $right]
}
proc ::hision::single {objects label} {
    if {[llength $objects] != 1} { error "Expected exactly one $label, got: $objects" }
    return $objects
}
