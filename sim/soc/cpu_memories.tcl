# Use the same cache RAM implementation and read latency as the FPGA build.
namespace eval hision {}
source [file join [file dirname [info script]] ../../fpga/scripts/cpu_memories.tcl]
if {[llength $argv] != 2} { error "Usage: cpu_memories.tcl RTL_DIR OUTPUT" }
::hision::cpu_memories [lindex $argv 0] [lindex $argv 1]
