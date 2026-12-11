# Run without Vivado. Sparse model: 2 GiB addressing and four physical x16 lanes.
# These fault injections verify the test algorithm, not MIG or real memory.
source [file join [file dirname [info script]] ../scripts/jtag.tcl]
set ::hision::debug::cfg [dict create ddr_bytes 0x80000000]
set ::hision::debug::map [dict create ddr_base 0x80000000]
proc reset_model {{mask 0x7fffffff} {lane -1} {fault none}} {
    set ::memory [dict create]
    set ::address_mask $mask
    set ::fault_lane $lane
    set ::fault_type $fault
    set ::stopped 0
    set ::ready 0
    set ::highest 0
    set ::lane_or [dict create 0 0 1 0 2 0 3 0]
    set ::lane_and [dict create 0 65535 1 65535 2 65535 3 65535]
}
proc ::hision::debug::stop {args} { set ::stopped 1 }
proc ::hision::debug::wait_ddr {args} { set ::ready 1 }
proc ::hision::debug::write32 {address value} {
    if {!$::stopped} { error "Memory writes before CPU reset" }
    if {!$::ready} { error "Memory writes before DDR readiness" }
    if {$address < 0x80000000 || $address > 0xfffffffc || ($address & 3)} {
        error "Invalid DDR address $address"
    }
    if {$value < 0 || $value > 0xffffffff} { error "Invalid 32-bit write value: $value" }
    set ::highest [expr {max($address,$::highest)}]
    # A narrow word at address[2]=0 selects DQ[31:0], and at 1 DQ[63:32].
    # Record both 16-bit devices within the selected half of the physical bus.
    set first_lane [expr {($address & 4) ? 2 : 0}]
    for {set half 0} {$half < 2} {incr half} {
        set lane [expr {$first_lane+$half}]
        set bits [expr {($value >> (16*$half)) & 0xffff}]
        dict set ::lane_or $lane [expr {[dict get $::lane_or $lane] | $bits}]
        dict set ::lane_and $lane [expr {[dict get $::lane_and $lane] & $bits}]
    }
    dict set ::memory [expr {$address & $::address_mask}] $value
}
proc ::hision::debug::read32 {address} {
    set value [dict get $::memory [expr {$address & $::address_mask}]]
    set first_lane [expr {($address & 4) ? 2 : 0}]
    if {$::fault_lane == $first_lane || $::fault_lane == $first_lane+1} {
        set mask [expr {0xffff << (16*($::fault_lane-$first_lane))}]
        switch -- $::fault_type {
            stuck0 { set value [expr {$value & ~$mask}] }
            stuck1 { set value [expr {$value | $mask}] }
            default { error "Unknown injected data fault: $::fault_type" }
        }
    }
    return [expr {$value & 0xffffffff}]
}
proc expect_fault {label} {
    if {![catch {hision::debug::test_ddr} result]} { error "Did not detect $label" }
    if {![string match {DDR address/data test failed*} $result]} { error $result }
}

reset_model
hision::debug::test_ddr
if {$::highest != 0xfffffffc} { error "Full DDR aperture was not exercised" }
foreach lane {0 1 2 3} {
    if {[dict get $::lane_or $lane] != 65535 || [dict get $::lane_and $lane] != 0} {
        error "Not every bit in physical x16 lane $lane was written both zero and one"
    }
}
# Each independent word-address bit, including bit 2 (the two 64-bit halves),
# must detect aliasing when that address line is absent/stuck low.
for {set bit 2} {$bit <= 30} {incr bit} {
    set mask [expr {0x7fffffff & ~(1 << $bit)}]
    reset_model $mask
    expect_fault "address bit $bit alias"
}
# Also model smaller 512 MiB / 1 GiB apertures by losing multiple upper bits.
foreach mask {0x1fffffff 0x3fffffff 0x5fffffff 0x7ffffffb} {
    reset_model $mask
    expect_fault "DDR aperture alias $mask"
}
foreach lane {0 1 2 3} {
    foreach fault {stuck0 stuck1} {
        reset_model 0x7fffffff $lane $fault
        expect_fault "physical x16 lane $lane $fault"
    }
}
puts "JTAG DDR test logic PASS: 2 GiB range, 29 address bits, four x16 lanes and stuck-0/stuck-1 faults"
