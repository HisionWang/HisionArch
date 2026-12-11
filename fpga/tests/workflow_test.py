#!/usr/bin/env python3
"""Check stage boundaries without Vivado, a license, or FPGA access.

Vivado calls are replaced with recording Tcl stubs in a temporary checkout.
The tests exercise orchestration and refusal paths, not synthesis correctness.
"""

from pathlib import Path
import json
import os
import re
import shutil
import subprocess
import tempfile
import unittest


ROOT = Path(__file__).resolve().parents[2]


def run(command, cwd=ROOT):
    environment = os.environ.copy()
    # Do not inherit a parent make's jobserver or command-line target overrides.
    for name in ("MAKEFLAGS", "MFLAGS", "MAKELEVEL"):
        environment.pop(name, None)
    return subprocess.run(command, cwd=cwd, env=environment, text=True,
                          stdout=subprocess.PIPE, stderr=subprocess.STDOUT)


class MakeBoundaryTests(unittest.TestCase):
    def recipe(self, target):
        result = run(["make", "--no-print-directory", "-n", target,
                      "VIVADO=vivado", "JOBS=3"])
        self.assertEqual(result.returncode, 0, result.stdout)
        return result.stdout

    def test_project_does_not_generate_rtl_or_run_synthesis(self):
        output = self.recipe("fpga-project")
        self.assertIn("create_project.tcl", output)
        for forbidden in ("elaborate.sh", "soc-config.py", "check_target.tcl",
                          "run_stage.tcl", "sbt"):
            self.assertNotIn(forbidden, output)

    def test_build_stages_use_only_the_existing_project(self):
        for target, action in (("fpga-synth", "synth"), ("fpga-impl", "impl"),
                               ("fpga-bitstream", "bitstream")):
            with self.subTest(target=target):
                output = self.recipe(target)
                self.assertIn("run_stage.tcl", output)
                self.assertIn(action, output)
                self.assertEqual(output.count("-source"), 1)
                for forbidden in ("create_project.tcl", "elaborate.sh",
                                  "soc-config.py", "check_target.tcl", "sbt"):
                    self.assertNotIn(forbidden, output)

    def test_test_command_does_not_run_board_check(self):
        output = self.recipe("fpga-test")
        self.assertIn("jtag_ddr_test.tcl", output)
        self.assertIn("check_ddr_guard.sh", output)
        self.assertNotIn("check_target.tcl", output)
        self.assertNotIn("elaborate.sh", output)

    def test_configuration_rtl_and_software_are_separate(self):
        config = self.recipe("soc-config")
        self.assertIn("soc-config.py", config)
        self.assertNotIn("elaborate.sh", config)
        rtl = self.recipe("soc-rtl")
        self.assertIn("elaborate.sh soc", rtl)
        self.assertNotIn("soc-config.py", rtl)
        software = self.recipe("soc-app")
        self.assertNotIn("elaborate.sh", software)
        self.assertNotIn("create_project.tcl", software)
        for line in software.splitlines():
            if re.search(r'python3\s+"[^"]*/soc-config\.py"', line):
                self.assertTrue("--check" in line or "--get" in line, line)


MOCK = r'''
proc event {name args} { puts "EVENT\t$name\t[join $args { }]" }
proc version {args} { return 2023.2 }
proc current_project {} { return hision_soc }
proc get_filesets {name} { return $name }
proc open_project {args} { event open_project {*}$args }
proc create_project {args} { event create_project {*}$args; error "Unexpected project creation" }
proc close_project {} { event close_project }
proc close_design {} {}
proc get_runs {args} {
    set name [lindex $args end]
    if {[dict exists $::run_props $name]} { return $name }
    return {}
}
proc get_property {name object} {
    if {$name eq "PART" && $object eq "hision_soc"} { return xc7k325tffg900-2 }
    if {$name eq "TOP" && $object eq "sources_1"} { return hision_soc_wrapper }
    if {$name eq "SLACK"} { return [dict get $::slack $object] }
    if {[dict exists $::run_props $object $name]} {
        return [dict get $::run_props $object $name]
    }
    error "Unexpected property $name on $object"
}
proc reset_runs {name args} {
    event reset_runs $name {*}$args
    dict set ::run_props $name STATUS {Not started}
    dict set ::run_props $name PROGRESS 0%
    dict set ::run_props $name NEEDS_REFRESH 0
}
proc launch_runs {args} {
    event launch_runs {*}$args
    set ::launched $args
}
proc wait_on_run {name} {
    event wait_on_run $name
    if {$::run_failure} {
        dict set ::run_props $name STATUS {ERROR: mock run failure}
        dict set ::run_props $name PROGRESS 50%
    } else {
        set step [expr {$name eq "synth_1" ? "synth_design" : "route_design"}]
        dict set ::run_props $name STATUS "$step Complete!"
        dict set ::run_props $name PROGRESS 100%
        dict set ::run_props $name NEEDS_REFRESH 0
    }
}
proc open_run {args} { event open_run {*}$args }
proc report_timing_summary {args} { event report_timing_summary {*}$args }
proc report_utilization {args} { event report_utilization {*}$args }
proc report_drc {args} { event report_drc {*}$args }
proc get_timing_paths {args} {
    set delay [lindex $args [expr {[lsearch -exact $args -delay_type]+1}]]
    if {$delay eq $::missing_timing} { return {} }
    return timing_$delay
}
proc write_bitstream {args} { event write_bitstream {*}$args }
rename exit real_exit
proc exit {{code 0}} { return -code error "MOCK_EXIT_$code" }
'''


class VivadoStageTests(unittest.TestCase):
    def setUp(self):
        self.temporary = tempfile.TemporaryDirectory(prefix="hision-workflow-")
        self.addCleanup(self.temporary.cleanup)
        self.root = Path(self.temporary.name)
        shutil.copytree(ROOT / "fpga/scripts", self.root / "fpga/scripts")
        (self.root / "scripts").mkdir()
        shutil.copy2(ROOT / "scripts/soc-config.py", self.root / "scripts/soc-config.py")
        shutil.copy2(ROOT / "scripts/fingerprint.py", self.root / "scripts/fingerprint.py")
        (self.root / "hardware/soc/config").mkdir(parents=True)
        shutil.copy2(ROOT / "hardware/soc/config/base.json",
                     self.root / "hardware/soc/config/base.json")
        result = run(["python3", "scripts/soc-config.py"], self.root)
        self.assertEqual(result.returncode, 0, result.stdout)
        board = self.root / "fpga/targets/mock"
        board.mkdir(parents=True)
        (board / "board.xdc").touch()
        (board / "memory.tcl").touch()
        self.target = board / "target.tcl"
        self.target.write_text("""dict create name mock part xc7k325tffg900-2 \\
    vivado_version 2023.2 axi_clock_hz 25000000 ddr_bytes 0x80000000 \\
    led_width 32 led_active_low 0 uart_baud 9600 xdc_files board.xdc \\
    memory_provider_tcl memory.tcl
""")
        self.project = self.root / "build/fpga/mock/hision_soc.xpr"
        self.project.parent.mkdir(parents=True)
        self.project.touch()
        self.rtl = self.root / "build/rtl/soc/core_top.v"
        self.rtl.parent.mkdir(parents=True)
        self.rtl.touch()
        self.signature = self.project.parent / "project-inputs.sha256"
        signature_script = self.root / "signature.tcl"
        signature_script.write_text(f'''
source {{{self.root / "fpga/scripts/common.tcl"}}}
set cfg [hision::load_target {{{self.target}}}]
set map [hision::load_map]
set stream [open {{{self.signature}}} w]
puts $stream [hision::project_signature $cfg $map]
close $stream
''')
        result = run(["tclsh", str(signature_script)], self.root)
        self.assertEqual(result.returncode, 0, result.stdout)
        self.run_directory = self.project.parent / "hision_soc.runs"
        for name, filename in (("synth_1", "hision_soc_wrapper.dcp"),
                               ("impl_1", "hision_soc_wrapper_routed.dcp")):
            directory = self.run_directory / name
            directory.mkdir(parents=True)
            (directory / filename).touch()

    def scenario(self, action, *, synth="synth_design Complete!",
                 impl="route_design Complete!", stale="", progress="100%",
                 failed_run=False, setup=0.1, hold=0.1, missing="", entry="run_stage.tcl"):
        arguments = f"{action} {'3' if action != 'bitstream' else ''}" if entry == "run_stage.tcl" else ""
        harness = self.root / "mock.tcl"
        harness.write_text(MOCK + f'''
set run_props [dict create \\
    synth_1 [dict create STATUS {{{synth}}} PROGRESS {{{progress}}} NEEDS_REFRESH {int(stale == "synth_1")} DIRECTORY {{{self.run_directory / "synth_1"}}}] \\
    impl_1 [dict create STATUS {{{impl}}} PROGRESS {{{progress}}} NEEDS_REFRESH {int(stale == "impl_1")} DIRECTORY {{{self.run_directory / "impl_1"}}}]]
set slack [dict create timing_max {setup} timing_min {hold}]
set missing_timing {{{missing}}}
set run_failure {int(failed_run)}
set argv [list {{{self.target}}} {arguments}]
set argc [llength $argv]
set stage_script {{{self.root / "fpga/scripts" / entry}}}
set status [catch {{source $stage_script}} result]
if {{$result eq "MOCK_EXIT_0"}} {{ set status 0; set result {{}} }}
puts "RESULT\\t$status\\t$result"
''')
        result = run(["tclsh", str(harness)], self.root)
        self.assertEqual(result.returncode, 0, result.stdout)
        lines = result.stdout.splitlines()
        events = [line.split("\t", 2)[1:] for line in lines if line.startswith("EVENT\t")]
        outcomes = [line.split("\t", 2)[1:] for line in lines if line.startswith("RESULT\t")]
        self.assertEqual(len(outcomes), 1, result.stdout)
        return int(outcomes[0][0]), outcomes[0][1], events, result.stdout

    def assert_refused(self, result, hint):
        code, message, events, output = result
        self.assertNotEqual(code, 0, output)
        self.assertIn(hint, message)
        self.assertFalse(any(event[0] in ("create_project", "launch_runs", "write_bitstream", "reset_runs")
                             for event in events), output)

    def test_project_creation_requires_existing_rtl(self):
        self.project.unlink()
        self.rtl.unlink()
        self.assert_refused(self.scenario("project", entry="create_project.tcl"), "make soc-rtl")
        self.assertFalse(self.rtl.exists())
        self.assertFalse(self.project.exists())

    def test_project_creation_does_not_generate_missing_configuration(self):
        self.project.unlink()
        header = self.root / "build/soc/hision_soc_map.vh"
        header.unlink()
        self.assert_refused(self.scenario("project", entry="create_project.tcl"), "make soc-config")
        self.assertFalse(header.exists())
        self.assertFalse(self.project.exists())

    def assert_project_recreation_required(self):
        for action in ("synth", "impl", "bitstream"):
            with self.subTest(action=action):
                self.assert_refused(self.scenario(action), "make fpga-project")

    def test_missing_project_signature_prevents_all_stages(self):
        self.signature.unlink()
        self.assert_project_recreation_required()
        self.assertFalse(self.signature.exists())

    def test_changed_target_prevents_all_stages(self):
        self.target.write_text(self.target.read_text().replace("25000000", "20000000"))
        self.assert_project_recreation_required()

    def test_missing_implementation_xdc_refuses_before_running(self):
        target = self.target.read_text().strip()
        self.target.write_text("set cfg [" + target + "]\n"
                               "dict set cfg implementation_xdc_files {missing_impl.xdc}\n"
                               "return $cfg\n")
        for action in ("synth", "impl", "bitstream"):
            with self.subTest(action=action):
                self.assert_refused(self.scenario(action),
                                    "Board input does not exist: missing_impl.xdc")

    def test_registering_implementation_xdc_requires_project_recreation(self):
        (self.target.parent / "clocking_impl.xdc").touch()
        target = self.target.read_text().strip()
        self.target.write_text("set cfg [" + target + "]\n"
                               "dict set cfg implementation_xdc_files {clocking_impl.xdc}\n"
                               "return $cfg\n")
        self.assert_project_recreation_required()

    def test_changed_map_requires_project_recreation_even_after_config_generation(self):
        source = self.root / "hardware/soc/config/base.json"
        data = json.loads(source.read_text())
        data["gpio_base"] = "0x40030000"
        source.write_text(json.dumps(data))
        result = run(["python3", "scripts/soc-config.py"], self.root)
        self.assertEqual(result.returncode, 0, result.stdout)
        self.assert_project_recreation_required()

    def test_changed_memory_provider_prevents_all_stages(self):
        provider = self.target.parent / "memory.tcl"
        provider.write_text("# Updated memory wiring\n")
        self.assert_project_recreation_required()

    def test_added_rtl_file_requires_project_recreation(self):
        (self.rtl.parent / "new_module.v").touch()
        self.assert_project_recreation_required()

    def test_missing_project_never_creates_one(self):
        self.project.unlink()
        for action in ("synth", "impl", "bitstream"):
            with self.subTest(action=action):
                self.assert_refused(self.scenario(action), "make fpga-project")
        self.assertFalse(self.project.exists())

    def test_implementation_requires_completed_current_synthesis(self):
        for options in ({"synth": "Not started"}, {"stale": "synth_1"},
                        {"synth": "synth_design ERROR"}, {"progress": "50%"}):
            with self.subTest(options=options):
                self.assert_refused(self.scenario("impl", **options), "make fpga-synth")

    def test_bitstream_requires_completed_current_runs(self):
        for options, hint in (({"synth": "Not started"}, "make fpga-synth"),
                              ({"stale": "synth_1"}, "make fpga-synth"),
                              ({"impl": "Not started"}, "make fpga-impl"),
                              ({"impl": "place_design Complete!"}, "make fpga-impl"),
                              ({"stale": "impl_1"}, "make fpga-impl")):
            with self.subTest(options=options):
                self.assert_refused(self.scenario("bitstream", **options), hint)

    def test_missing_synthesis_checkpoint_does_not_trigger_synthesis(self):
        (self.run_directory / "synth_1/hision_soc_wrapper.dcp").unlink()
        for action in ("impl", "bitstream"):
            with self.subTest(action=action):
                self.assert_refused(self.scenario(action), "make fpga-synth")

    def test_missing_routed_checkpoint_does_not_trigger_implementation(self):
        (self.run_directory / "impl_1/hision_soc_wrapper_routed.dcp").unlink()
        self.assert_refused(self.scenario("bitstream"), "make fpga-impl")

    def test_current_runs_can_be_reused(self):
        for action in ("synth", "impl"):
            with self.subTest(action=action):
                code, _, events, output = self.scenario(action)
                self.assertEqual(code, 0, output)
                self.assertFalse(any(event[0] in ("launch_runs", "reset_runs", "write_bitstream")
                                     for event in events), output)

    def test_stale_own_run_is_reset_and_rebuilt(self):
        for action, name in (("synth", "synth_1"), ("impl", "impl_1")):
            with self.subTest(action=action):
                code, _, events, output = self.scenario(action, stale=name)
                self.assertEqual(code, 0, output)
                resets = [event[1] for event in events if event[0] == "reset_runs"]
                self.assertEqual(resets, [name], output)
                launches = [event[1] for event in events if event[0] == "launch_runs"]
                self.assertEqual(len(launches), 1, output)
                self.assertIn(name, launches[0])
                self.assertFalse(any(event[0] == "write_bitstream" for event in events), output)

    def test_active_runs_are_not_reset(self):
        for action, options in (("synth", {"synth": "Running synth_design"}),
                                 ("impl", {"impl": "Queued"})):
            with self.subTest(action=action):
                self.assert_refused(self.scenario(action, **options), "already active")

    def test_synthesis_starts_only_synthesis(self):
        code, _, events, output = self.scenario("synth", synth="Not started", impl="Not started")
        self.assertEqual(code, 0, output)
        launches = [event[1] for event in events if event[0] == "launch_runs"]
        self.assertEqual(len(launches), 1, output)
        self.assertIn("synth_1", launches[0])
        self.assertNotIn("impl_1", launches[0])
        self.assertFalse(any(event[0] == "write_bitstream" for event in events), output)

    def test_implementation_starts_only_routing(self):
        code, _, events, output = self.scenario("impl", impl="Not started")
        self.assertEqual(code, 0, output)
        launches = [event[1] for event in events if event[0] == "launch_runs"]
        self.assertEqual(len(launches), 1, output)
        self.assertIn("impl_1", launches[0])
        self.assertIn("-to_step route_design", launches[0])
        self.assertNotIn("synth_1", launches[0])
        self.assertFalse(any(event[0] == "write_bitstream" for event in events), output)

    def test_bitstream_never_launches_runs(self):
        code, _, events, output = self.scenario("bitstream")
        self.assertEqual(code, 0, output)
        self.assertFalse(any(event[0] == "launch_runs" for event in events), output)
        writes = [event[1] for event in events if event[0] == "write_bitstream"]
        self.assertEqual(len(writes), 1, output)
        self.assertIn(str(self.project.parent / "hision_soc.bit"), writes[0])

    def test_failed_run_does_not_continue(self):
        for action in ("synth", "impl"):
            with self.subTest(action=action):
                code, _, events, output = self.scenario(action, synth="Not started" if action == "synth"
                                                       else "synth_design Complete!",
                                                       impl="Not started", failed_run=True)
                self.assertNotEqual(code, 0, output)
                self.assertEqual(sum(event[0] == "launch_runs" for event in events), 1, output)
                self.assertFalse(any(event[0] == "write_bitstream" for event in events), output)

    def test_missing_or_negative_timing_prevents_bitstream(self):
        for options in ({"setup": -0.1}, {"hold": -0.1}, {"missing": "max"}, {"missing": "min"}):
            with self.subTest(options=options):
                code, _, events, output = self.scenario("bitstream", **options)
                self.assertNotEqual(code, 0, output)
                self.assertFalse(any(event[0] in ("launch_runs", "write_bitstream") for event in events), output)


if __name__ == "__main__":
    unittest.main(verbosity=2)
