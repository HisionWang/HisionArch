source [file join [file dirname [info script]] common.tcl]
source [file join [file dirname [info script]] cpu_memories.tcl]
source [file join [file dirname [info script]] build_bd.tcl]
if {$argc != 1} { error "Usage: create_project.tcl target.tcl (create only)" }
set cfg [hision::validate [hision::load_target [lindex $argv 0]]]
if {[version -short] ne [dict get $cfg vivado_version]} {
    error "Target pins Vivado [dict get $cfg vivado_version]; current tool is [version -short]"
}
set root [hision::root]
set rtl [file join $root build rtl soc]
if {![file isfile [file join $rtl core_top.v]]} { error "Run make soc-rtl first" }
set map [hision::load_map]
set signature [hision::project_signature $cfg $map]
set dir [file join $root build fpga [dict get $cfg name]]
if {[file exists [file join $dir hision_soc.xpr]]} {
    error "Generated project already exists: $dir. Open it in Vivado or run make fpga-synth. To recreate it, first back up and move the generated directory."
}
file mkdir $dir
create_project hision_soc $dir -part [dict get $cfg part]
set_property target_language Verilog [current_project]
set_property simulator_language Mixed [current_project]
set memories [hision::cpu_memories $rtl [file join $dir cpu_memories.v]]
add_files -norecurse [glob -directory $rtl *.v]
add_files -norecurse [glob -directory [file join $root hardware soc rtl] *.sv]
add_files -norecurse [file join $dir cpu_memories.v]
set_property include_dirs [list [file join $root build soc]] [get_filesets sources_1]
foreach xdc [dict get $cfg xdc_files] { add_files -fileset constrs_1 [hision::target_path $cfg $xdc] }
update_compile_order -fileset sources_1
hision::build_bd $cfg $map
set bd [get_files */hision_soc.bd]
generate_target all $bd
add_files -norecurse [make_wrapper -files $bd -top]
set_property top hision_soc_wrapper [get_filesets sources_1]
update_compile_order -fileset sources_1
set stream [open [file join $dir build-manifest.txt] w]
puts $stream "Vivado: [version -short]"
puts $stream "Target: $cfg"
puts $stream "Map: $map"
puts $stream "CPU revision: [exec git -C [file join $root hardware cpu miniXiangShan] rev-parse HEAD]"
puts $stream "CPU memories: $memories"
foreach cell [get_bd_cells -hier -filter {TYPE == ip}] { puts $stream "$cell [get_property VLNV $cell]" }
close $stream
set stream [open [file join $dir project-inputs.sha256] w]
puts $stream $signature
close $stream
puts "Created [file join $dir hision_soc.xpr]"
close_project
exit
