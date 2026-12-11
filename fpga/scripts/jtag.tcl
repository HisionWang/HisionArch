# Source in Vivado Hardware Manager after programming the FPGA.
source [file join [file dirname [info script]] common.tcl]
namespace eval hision::debug { variable axis {}; variable cfg {}; variable map {} }
proc ::hision::debug::attach {target_file {axis_name {}}} {
    variable cfg; variable map; variable axis
    set cfg [::hision::validate [::hision::load_target $target_file]]
    set map [::hision::load_map]
    set candidates [get_hw_axis -quiet]
    if {$axis_name ne {}} { set candidates [get_hw_axis -quiet $axis_name] }
    set axis [::hision::single $candidates {JTAG AXI master (pass its exact name if there are several)}]
    reset_hw_axi $axis
    set id [read32 [expr {[dict get $map sysctrl_base]+[dict get $map sys_id_offset]}]]
    if {$id != [dict get $map sys_id]} { error [format "Unexpected SoC ID: 0x%08x" $id] }
    puts "Attached to $axis; CPU state: [status]"
}
# A single AXI4 INCR burst. DATA is kept in Vivado's textual order here;
# load_bin determines the write/read word orders independently before batching.
proc ::hision::debug::burst_transaction {type address length {data {}}} {
    variable axis
    if {$axis eq {}} { error "Call hision::debug::attach first" }
    if {$type ni {READ WRITE}} { error "Expected READ or WRITE transaction" }
    if {![string is integer -strict $length] || $length < 1 || $length > 256} {
        error "AXI burst length must be 1..256 words"
    }
    if {![string is wideinteger -strict $address] || $address < 0 || $address > 0xfffffffc || ($address & 3)} {
        error "Unaligned or out-of-range 32-bit AXI address"
    }
    set end [expr {$address+4*$length-1}]
    if {$end > 0xffffffff || ($address >> 12) != ($end >> 12)} {
        error "AXI burst exceeds address space or crosses a 4 KiB boundary"
    }
    set options [list -type $type -address [format %08x $address] -len $length -burst INCR -cache 0]
    if {$type eq "WRITE"} {
        regsub -all {[_[:space:]]} $data {} packed
        if {![regexp {^[0-9a-fA-F]+$} $packed] || [string length $packed] != 8*$length} {
            error "Write data must contain exactly $length 32-bit words"
        }
        lappend options -data $data
    }
    set name hision_debug_transfer
    set old [get_hw_axi_txns -quiet $name]
    if {[llength $old]} { delete_hw_axi_txn $old }
    set txn [create_hw_axi_txn $name $axis {*}$options]
    set code [catch {
        run_hw_axi $txn
        set result {}
        if {$type eq "READ"} {
            regsub -all {[_[:space:]]} [get_property DATA $txn] {} result
            if {![regexp {^[0-9a-fA-F]+$} $result]} { error "Unexpected read data: $result" }
            if {$length == 1 && [string length $result] <= 8} {
                set result [format %08x [expr 0x$result]]
            } elseif {[string length $result] != 8*$length} {
                error "Unexpected read data length for $length-word burst: [string length $result] hex digits"
            }
            set result [string tolower $result]
        }
        set result
    } result options]
    if {$code} {
        catch {delete_hw_axi_txn $txn}
        return -options $options $result
    }
    delete_hw_axi_txn $txn
    return $result
}
proc ::hision::debug::transaction {type address {value 0}} {
    if {$type eq "WRITE"} {
        burst_transaction WRITE $address 1 [format %08x [expr {$value & 0xffffffff}]]
        return
    }
    if {$type ne "READ"} { error "Expected READ or WRITE transaction" }
    set data [burst_transaction READ $address 1]
    return [expr 0x$data]
}
# UG908 and UG936 describe opposite textual burst word orders. Probe two
# distinct words, then inspect them using independent single-word reads so a
# symmetric write/read reversal cannot pass verification with a reversed image.
# The probe occupies only the current image block and is overwritten below.
proc ::hision::debug::burst_orders {address} {
    set probe {01234567 89abcdef}
    burst_transaction WRITE $address 2 [join $probe _]
    set actual [list [format %08x [read32 $address]] [format %08x [read32 [expr {$address+4}]]]]
    if {$actual eq $probe} {
        set write_reverse 0
    } elseif {$actual eq [lreverse $probe]} {
        set write_reverse 1
    } else {
        error "Burst word-order probe failed at [format 0x%08x $address]: $actual"
    }
    set data [burst_transaction READ $address 2]
    if {$data eq [join $actual {}]} {
        set read_reverse 0
    } elseif {$data eq [join [lreverse $actual] {}]} {
        set read_reverse 1
    } else {
        error "Burst read-order probe failed at [format 0x%08x $address]: $data"
    }
    return [list $write_reverse $read_reverse]
}
proc ::hision::debug::read32 {address} { transaction READ $address }
proc ::hision::debug::write32 {address value} { transaction WRITE $address $value }
proc ::hision::debug::status {} {
    variable map
    set value [read32 [expr {[dict get $map sysctrl_base]+[dict get $map sys_status_offset]}]]
    return [dict create ddr_ready [expr {$value & 1}] cpu_in_reset [expr {($value>>1)&1}] \
        bus_busy [expr {($value>>2)&1}] run_requested [expr {($value>>3)&1}] bus_error [expr {($value>>4)&1}]]
}
proc ::hision::debug::stop {{timeout_ms 10000}} {
    variable map
    write32 [expr {[dict get $map sysctrl_base]+[dict get $map sys_control_offset]}] 0
    set deadline [expr {[clock milliseconds]+$timeout_ms}]
    while {![dict get [status] cpu_in_reset]} {
        if {[clock milliseconds] > $deadline} { error "CPU AXI drain timed out; inspect DDR/fabric or apply board reset" }
        after 10
    }
}
proc ::hision::debug::wait_ddr {{timeout_ms 30000}} {
    set deadline [expr {[clock milliseconds]+$timeout_ms}]
    while {![dict get [status] ddr_ready]} {
        if {[clock milliseconds] > $deadline} { error "DDR calibration timed out" }
        after 10
    }
}
proc ::hision::debug::load_bin {path {burst_words 256}} {
    variable map; variable cfg
    if {![string is integer -strict $burst_words] || $burst_words < 1 || $burst_words > 256} {
        error "burst_words must be 1..256 (32-bit words)"
    }
    set stream [open $path rb]
    set image [read $stream]
    close $stream
    set bytes [string length $image]
    set padded [expr {($bytes+3)&~3}]
    if {$bytes == 0 || $padded > [dict get $cfg ddr_bytes]} { error "Empty image or image exceeds DDR aperture" }
    set base [dict get $map ddr_base]
    if {$base < 0 || ($base & 3) || $base+$padded > 0x100000000} { error "Image exceeds aligned 32-bit AXI address space" }
    append image [string repeat \x00 [expr {$padded-$bytes}]]
    stop
    wait_ddr
    set write_reverse 0
    set read_reverse 0
    set order_checked 0
    set started [clock milliseconds]
    set reported $started
    for {set off 0} {$off < $padded} {incr off [expr {4*$count}]} {
        set address [expr {$base+$off}]
        # AXI4 permits at most 256 beats and forbids crossing 4 KiB boundaries.
        set count [expr {min($burst_words, ($padded-$off)/4, (4096-($address&4095))/4)}]
        if {$count > 1 && !$order_checked} {
            lassign [burst_orders $address] write_reverse read_reverse
            set order_checked 1
        }
        # Construct little-endian 32-bit values independently of host endianness.
        binary scan [string range $image $off [expr {$off+4*$count-1}]] c* octets
        set expected {}
        foreach {a b c d} $octets {
            lappend expected [format %08x [expr {($a&255)|(($b&255)<<8)|(($c&255)<<16)|(($d&255)<<24)}]]
        }
        set words $expected
        if {$write_reverse} { set words [lreverse $words] }
        burst_transaction WRITE $address $count [join $words _]
        set actual [regexp -all -inline {[0-9a-f]{8}} [burst_transaction READ $address $count]]
        if {$read_reverse} { set actual [lreverse $actual] }
        set index 0
        foreach wanted $expected got $actual {
            if {$got ne $wanted} {
                error [format "Readback mismatch at 0x%08x: expected 0x%s, got 0x%s" [expr {$address+4*$index}] $wanted $got]
            }
            incr index
        }
        set now [clock milliseconds]
        if {$now-$reported >= 1000} {
            puts "Download/readback: [expr {min($off+4*$count,$bytes)}]/$bytes bytes"
            set reported $now
        }
    }
    puts [format "Loaded and read back %d bytes at 0x%x in %.2f s (burst up to %d words); CPU remains in reset" \
        $bytes $base [expr {([clock milliseconds]-$started)/1000.0}] $burst_words]
}
# Destructive sparse DDR test. Run before load_bin, with the CPU in reset.
# Write all addresses before reading any back to detect address aliasing.
# Both halves of every sampled 64-bit word exercise all four x16 devices.
proc ::hision::debug::test_ddr {} {
    variable cfg; variable map
    stop
    wait_ddr
    set bytes [dict get $cfg ddr_bytes]
    set base [dict get $map ddr_base]
    set offsets [list 0 4 [expr {$bytes-8}] [expr {$bytes-4}]]
    # Probe every address bit as well as the top of the mapped aperture.
    for {set bit 3} {(1 << $bit) < $bytes} {incr bit} {
        lappend offsets [expr {1 << $bit}] [expr {(1 << $bit)+4}]
    }
    set offsets [lsort -integer -unique $offsets]
    foreach salt {0xa5a55a5a 0x5a5aa5a5} {
        foreach offset $offsets {
            set address [expr {$base+$offset}]
            write32 $address [expr {($address ^ $salt) & 0xffffffff}]
        }
        foreach offset $offsets {
            set address [expr {$base+$offset}]
            set expected [expr {($address ^ $salt) & 0xffffffff}]
            set actual [read32 $address]
            if {$actual != $expected} {
                error [format "DDR address/data test failed at 0x%08x: expected 0x%08x, got 0x%08x" $address $expected $actual]
            }
        }
    }
    puts "DDR sparse test passed: [llength $offsets] words across $bytes bytes; not an exhaustive memory test. Reload the program before RUN."
}
proc ::hision::debug::run {} {
    variable map
    wait_ddr
    if {![dict get [status] cpu_in_reset]} { error "Stop/reset the CPU before a cold start" }
    write32 [expr {[dict get $map sysctrl_base]+[dict get $map sys_control_offset]}] 1
    puts "CPU released at [format 0x%x [dict get $map reset_pc]]"
}
