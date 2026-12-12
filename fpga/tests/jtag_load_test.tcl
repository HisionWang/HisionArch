# Offline Hardware Manager model. Exercise the real loader/transaction code;
# only Vivado's hardware commands, CPU stop and DDR wait are replaced.
source [file join [file dirname [info script]] ../scripts/jtag.tcl]
set ::passed 0
set ::failed 0
proc assert {condition message} {
    if {![uplevel 1 [list expr $condition]]} { error $message }
}
proc test {name body} {
    if {[catch {uplevel 1 $body} result options]} {
        incr ::failed
        puts stderr "FAIL: $name: $result\n[dict get $options -errorinfo]"
    } else {
        incr ::passed
    }
}
proc expect_error {pattern body} {
    set code [catch {uplevel 1 $body} result]
    if {!$code || ![string match $pattern $result]} { error "Expected '$pattern', got code=$code '$result'" }
    assert {[dict size $::transactions] == 0} {Failed transaction was not deleted}
}
proc reset_model {{write_reverse 1} {read_reverse 1} {base 0x80000000}} {
    set ::hision::debug::axis fake_axi
    set ::hision::debug::cfg [dict create ddr_bytes 0x80000000]
    set ::hision::debug::map [dict create ddr_base $base]
    set ::write_reverse $write_reverse
    set ::read_reverse $read_reverse
    set ::base $base
    set ::memory [dict create]
    set ::transactions [dict create]
    set ::events {}
    set ::stopped 0
    set ::ready 0
    set ::corrupt_address -1
    set ::truncate_data 0
    set ::fail_type {}
    set ::data_style compact
    set ::limit 0x100000000
}
proc ::hision::debug::stop {args} { set ::stopped 1 }
proc ::hision::debug::wait_ddr {args} {
    assert {$::stopped} {DDR wait before CPU reset}
    set ::ready 1
}
proc ::hision::debug::run {} { error "Loader must not release the CPU" }
proc get_hw_axi_txns {args} {
    set name [lindex $args end]
    if {[dict exists $::transactions $name]} { return $name }
    return {}
}
proc create_hw_axi_txn {name axis args} {
    assert {$axis eq "fake_axi"} {Wrong AXI master}
    assert {![dict exists $::transactions $name]} {Leaked transaction name}
    set options [dict create {*}$args]
    set length [dict get $options -len]
    scan [dict get $options -address] %x address
    assert {$length >= 1 && $length <= 256} {Invalid AXI4 burst length}
    assert {($address & 3) == 0} {Unaligned AXI transaction}
    assert {($address / 4096) == (($address+4*$length-1) / 4096)} {AXI burst crosses a 4 KiB boundary}
    assert {$address >= $::base && $address+4*$length <= $::limit} {Transfer outside image bounds}
    assert {[dict get $options -burst] eq "INCR"} {Expected incrementing burst}
    assert {[dict get $options -cache] == 0} {Unexpected AXI cache attributes}
    dict set options address $address
    dict set ::transactions $name $options
    return $name
}
proc delete_hw_axi_txn {name} { dict unset ::transactions $name }
proc run_hw_axi {name} {
    assert {$::stopped && $::ready} {DDR access before reset/readiness}
    set txn [dict get $::transactions $name]
    set type [dict get $txn -type]
    set length [dict get $txn -len]
    set address [dict get $txn address]
    lappend ::events [list $type $address $length]
    if {$length > 2 && $type eq $::fail_type} { error "Injected JTAG $type failure" }
    if {$type eq "WRITE"} {
        # Model the external tool's wire format, independently of the loader.
        set packed [string map {_ {} { } {}} [dict get $txn -data]]
        set words [regexp -all -inline {........} $packed]
        assert {[llength $words] == $length} {Write payload length disagrees with burst}
        if {$::write_reverse} { set words [lreverse $words] }
        foreach word $words {
            scan $word %x value
            dict set ::memory $address $value
            incr address 4
        }
    } else {
        set words {}
        for {set i 0} {$i < $length} {incr i} {
            set value [dict get $::memory $address]
            if {$address == $::corrupt_address} { set value [expr {$value ^ 1}] }
            lappend words [format %08x $value]
            incr address 4
        }
        if {$::read_reverse} { set words [lreverse $words] }
        switch $::data_style {
            compact { set data [join $words {}] }
            separated { set data [string toupper [join $words "_ \n"]] }
            short {
                set data [join $words {}]
                if {$length == 1} {
                    set data [string trimleft $data 0]
                    if {$data eq {}} { set data 0 }
                }
            }
        }
        if {$::truncate_data && $length > 2} { set data [string range $data 8 end] }
        dict set ::transactions $name DATA $data
    }
}
proc get_property {property name} {
    assert {$property eq "DATA"} {Unexpected property}
    return [dict get $::transactions $name DATA]
}
proc image_bytes {length} {
    set data {}
    for {set i 0} {$i < $length} {incr i} {
        append data [binary format c [expr {($i*73+($i>>8)*19+128)&255}]]
    }
    return $data
}
proc load_image {image {burst_words 256}} {
    # Vivado 2023.2 embeds Tcl 8.5, which has no file tempfile subcommand.
    if {[info exists ::env(TMPDIR)] && $::env(TMPDIR) ne {}} {
        set temp_root $::env(TMPDIR)
    } else {
        set temp_root /tmp
    }
    set path [file join $temp_root "hision-jtag-load-test-[pid]-[clock clicks].bin"]
    set stream [open $path {WRONLY CREAT EXCL}]
    fconfigure $stream -translation binary
    puts -nonewline $stream $image
    close $stream
    set ::limit [expr {$::base+(([string length $image]+3)&~3)}]
    set code [catch {hision::debug::load_bin $path $burst_words} result options]
    file delete $path
    if {$code} { return -options $options $result }
}
proc check_image {image} {
    set padded [expr {([string length $image]+3)&~3}]
    append image [string repeat \x00 [expr {$padded-[string length $image]}]]
    # Check actual memory byte by byte, not just the loader's burst readback.
    binary scan $image c* bytes
    set offset 0
    foreach byte $bytes {
        set word [dict get $::memory [expr {$::base+($offset&~3)}]]
        set actual [expr {($word >> (8*($offset&3))) & 255}]
        assert {$actual == ($byte&255)} "Wrong program byte at offset $offset"
        incr offset
    }
    assert {[dict size $::memory] == $padded/4} {Touched words outside image}
    assert {[dict size $::transactions] == 0} {Transaction object leaked}
    assert {$::stopped && $::ready} {CPU/reset readiness contract violated}
}

# Both textual directions are tested independently: a symmetric reversal must
# never make the readback pass while actual DDR contains a reversed program.
foreach write_reverse {0 1} {
    foreach read_reverse {0 1} {
        foreach length {1 2 3 4 5 7 8 9 1023 1024 1025 4099} {
            test "orders $write_reverse/$read_reverse, $length bytes" {
                reset_model $write_reverse $read_reverse
                set image [image_bytes $length]
                load_image $image
                check_image $image
                set chunks [expr {($length+1023)/1024}]
                set expected [expr {2*$chunks+($length>4 ? 4 : 0)}]
                assert {[llength $::events] == $expected} {Unexpected transaction count; batching regressed}
            }
        }
    }
}
foreach burst_words {1 2 3 7 64 255} {
    test "custom burst $burst_words and page splitting" {
        reset_model
        set image [image_bytes 4115]
        load_image $image $burst_words
        check_image $image
        foreach event $::events {
            assert {[lindex $event 2] <= max($burst_words,2)} {Configured burst length exceeded}
        }
        if {$burst_words == 1} {
            assert {[llength $::events] == 2*1029} {Single-word fallback used bursts}
        }
    }
}
test {first word immediately before 4 KiB boundary} {
    reset_model 1 0 0x80000ffc
    set image [image_bytes 2057]
    load_image $image
    check_image $image
    lassign [lindex $::events 0] type address length
    assert {$type eq "WRITE" && $address == 0x80000ffc && $length == 1} {First page tail must use one word}
    assert {[llength $::events] == 12} {Unexpected page-tail transaction count}
}
foreach length {1024 3} base {0xfffffc00 0xfffffffc} {
    test "32-bit address space endpoint, $length bytes" {
        reset_model 1 1 $base
        set image [image_bytes $length]
        load_image $image
        check_image $image
    }
}
foreach style {separated short} {
    test "Vivado DATA format $style" {
        reset_model 0 1
        set ::data_style $style
        set image [string repeat \x00 1025]
        load_image $image
        check_image $image
    }
}
foreach invalid {0 -1 257 1.5 invalid} {
    test "reject invalid burst size $invalid" {
        reset_model
        expect_error {burst_words must be*} { load_image [image_bytes 16] $invalid }
        assert {!$::stopped && [llength $::events] == 0} {Invalid input accessed hardware}
    }
}
test {reject empty image} {
    reset_model
    expect_error {Empty image*} { load_image {} }
    assert {[llength $::events] == 0} {Empty image accessed hardware}
}
test {reject image exceeding DDR aperture} {
    reset_model
    dict set ::hision::debug::cfg ddr_bytes 4
    expect_error {Empty image or image exceeds DDR aperture} { load_image [image_bytes 5] }
    assert {[llength $::events] == 0} {Oversized image accessed hardware}
}
test {reject image exceeding 32-bit address space} {
    reset_model 1 1 0xfffffffc
    expect_error {Image exceeds aligned 32-bit AXI address space} { load_image [image_bytes 5] }
    assert {[llength $::events] == 0} {Out-of-range image accessed hardware}
}
test {report exact address on block readback corruption} {
    reset_model
    set ::corrupt_address [expr {$::base+20}]
    expect_error {Readback mismatch at 0x80000014:*} { load_image [image_bytes 64] }
    assert {$::stopped} {Failure released CPU}
}
test {probe rejects corrupted data} {
    reset_model
    set ::corrupt_address $::base
    expect_error {Burst word-order probe failed*} { load_image [image_bytes 64] }
}
test {reject truncated burst readback} {
    reset_model
    set ::truncate_data 1
    expect_error {Unexpected read data length*} { load_image [image_bytes 64] }
}
foreach type {READ WRITE} {
    test "cleanup after JTAG $type failure" {
        reset_model
        set ::fail_type $type
        expect_error "Injected JTAG $type failure" { load_image [image_bytes 64] }
        assert {$::stopped} {Failure released CPU}
    }
}
foreach arguments {
    {READ 0x80000001 1}
    {READ 0x80000000 0}
    {READ 0x80000000 257}
    {READ 0x80000ffc 2}
    {READ 0xfffffffc 2}
    {WRITE 0x80000000 2 deadbeef}
    {INVALID 0x80000000 1}
} {
    test "reject invalid raw burst $arguments" {
        reset_model
        expect_error {*} { hision::debug::burst_transaction {*}$arguments }
        assert {[llength $::events] == 0} {Invalid transaction reached hardware}
    }
}
puts "JTAG burst loader tests: $::passed passed, $::failed failed (offline model; no board accessed)"
if {$::failed} { exit 1 }
