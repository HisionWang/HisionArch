# Each invocation operates on one stage of an existing project. In particular,
# never let launch_runs silently schedule a missing prerequisite stage.
source [file join [file dirname [info script]] common.tcl]

proc ::hision::run_complete {run statuses} {
    set status [string trimright [get_property STATUS $run] !]
    expr {[get_property PROGRESS $run] eq "100%" &&
          ![get_property NEEDS_REFRESH $run] && $status in $statuses}
}
proc ::hision::require_run_complete {name statuses command} {
    set run [get_runs -quiet $name]
    if {[llength $run] != 1 || ![run_complete $run $statuses]} {
        error "$name is missing, incomplete, failed or out of date; run $command first. No prerequisite stage was started."
    }
    return $run
}
proc ::hision::require_checkpoint {run filename command} {
    set path [file join [get_property DIRECTORY $run] $filename]
    if {![file isfile $path]} {
        error "Checkpoint is missing: $path; run $command first. No prerequisite stage was started."
    }
}
proc ::hision::prepare_run {run} {
    set status [get_property STATUS $run]
    if {[string match -nocase {*running*} $status] ||
        [string match -nocase {*queued*} $status]} {
        error "Run is already active: $run ($status). Wait for it to finish."
    }
    if {$status ne "Not started"} { reset_runs $run }
}
proc ::hision::implementation_reports {dir} {
    report_timing_summary -file [file join $dir timing.rpt]
    report_utilization -file [file join $dir utilization.rpt]
    report_drc -file [file join $dir drc.rpt]
    foreach delay {max min} {
        set path [get_timing_paths -delay_type $delay -max_paths 1]
        if {![llength $path] || [get_property SLACK $path] < 0} {
            error "Timing is missing or failed ($delay); inspect timing.rpt and rerun make fpga-impl after fixing the design."
        }
    }
}

if {$argc < 2 || $argc > 3} {
    error "Usage: run_stage.tcl target.tcl synth|impl ?jobs? OR run_stage.tcl target.tcl bitstream"
}
set action [lindex $argv 1]
if {$action ni {synth impl bitstream}} { error "Unknown action $action" }
if {$action eq "bitstream" && $argc != 2} { error "bitstream does not launch runs; omit jobs" }
set jobs [expr {$argc == 3 ? [lindex $argv 2] : 8}]
if {![string is integer -strict $jobs] || $jobs < 1} { error "jobs must be positive" }
set cfg [hision::validate [hision::load_target [lindex $argv 0]]]
if {[version -short] ne [dict get $cfg vivado_version]} {
    error "Target pins Vivado [dict get $cfg vivado_version]; current tool is [version -short]"
}
set dir [file join [hision::root] build fpga [dict get $cfg name]]
set project [file join $dir hision_soc.xpr]
if {![file isfile $project]} { error "Project is missing: $project; run make fpga-project first" }
set map [hision::load_map]
set signature_file [file join $dir project-inputs.sha256]
set recreate "Back up and move $dir, then run make fpga-project. No prerequisite stage was started."
if {![file isfile $signature_file]} {
    error "Project input signature is missing. $recreate"
}
set stream [open $signature_file r]
set signature [string trim [read $stream]]
close $stream
if {$signature ne [hision::project_signature $cfg $map]} {
    error "Project configuration, BD generator inputs or RTL file set changed. $recreate"
}
open_project $project
if {[get_property PART [current_project]] ne [dict get $cfg part]} {
    error "Project part disagrees with target; select the matching TARGET or recreate the project"
}
set top [get_property TOP [get_filesets sources_1]]
if {$top ne "hision_soc_wrapper"} { error "Unexpected project top: $top" }

if {$action eq "synth"} {
    set run [hision::single [get_runs -quiet synth_1] {synth_1 run}]
    set checkpoint [file join [get_property DIRECTORY $run] ${top}.dcp]
    if {![hision::run_complete $run {"synth_design Complete"}] || ![file isfile $checkpoint]} {
        hision::prepare_run $run
        launch_runs synth_1 -jobs $jobs
        wait_on_run synth_1
    }
    set run [hision::require_run_complete synth_1 {"synth_design Complete"} {make fpga-synth}]
    hision::require_checkpoint $run ${top}.dcp {make fpga-synth}
    puts "Synthesis complete: $project"
} else {
    set synth [hision::require_run_complete synth_1 {"synth_design Complete"} {make fpga-synth}]
    hision::require_checkpoint $synth ${top}.dcp {make fpga-synth}
    set statuses {"route_design Complete" "write_bitstream Complete"}
    if {$action eq "impl"} {
        set run [hision::single [get_runs -quiet impl_1] {impl_1 run}]
        set checkpoint [file join [get_property DIRECTORY $run] ${top}_routed.dcp]
        if {![hision::run_complete $run $statuses] || ![file isfile $checkpoint]} {
            hision::prepare_run $run
            launch_runs impl_1 -to_step route_design -jobs $jobs
            wait_on_run impl_1
        }
    }
    set run [hision::require_run_complete impl_1 $statuses {make fpga-impl}]
    hision::require_checkpoint $run ${top}_routed.dcp {make fpga-impl}
    open_run impl_1
    hision::implementation_reports $dir
    if {$action eq "bitstream"} {
        write_bitstream -force [file join $dir hision_soc.bit]
        puts "Bitstream: [file join $dir hision_soc.bit]"
    } else {
        puts "Implementation complete: $project"
    }
}
close_project
exit
