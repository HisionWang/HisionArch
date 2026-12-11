#!/usr/bin/env python3
"""Check the XC7K325T target against board.txt and its full-width DDR pin map.

Runs Tcl target/XDC commands with a small port/property recorder instead of
parsing Tcl implementation text. This is a consistency check, not Vivado IP,
electrical, timing, or hardware validation.
"""
import argparse
import base64
import csv
import os
from pathlib import Path
import subprocess
import sys
import xml.etree.ElementTree as ET


ROOT = Path(__file__).resolve().parents[2]
DEFAULT_TARGET = ROOT / "fpga/targets/xc7k325t-v2.1/target.tcl"

TCL_RECORDER = r'''
proc emit {kind args} {
    set fields [list $kind]
    foreach value $args { lappend fields [binary encode base64 -maxlen 0 $value] }
    puts [join $fields "\t"]
}
proc get_ports {args} {
    set quiet 0
    set patterns {}
    foreach arg $args {
        if {$arg eq "-quiet"} { set quiet 1 } elseif {[string match -* $arg]} {
            error "Unsupported get_ports option in board XDC: $arg"
        } else { lappend patterns {*}$arg }
    }
    set result {}
    foreach pattern $patterns {
        # Vivado bus subscripts are literal brackets, with globbing inside them.
        set glob [string map [list {[} {\[} {]} {\]}] $pattern]
        set matches {}
        foreach port $::known_ports {
            if {$port eq $pattern || [string match $glob $port]} { lappend matches $port }
        }
        if {![llength $matches] && !$quiet} { error "XDC refers to unknown board port: $pattern" }
        lappend result {*}$matches
    }
    return [lsort -unique $result]
}
proc set_property {args} {
    if {[llength $args] != 3} { error "Unsupported set_property arguments: $args" }
    if {[lindex $args 0] eq "-dict"} {
        set properties [lindex $args 1]
    } else { set properties [list [lindex $args 0] [lindex $args 1]] }
    foreach port [lindex $args 2] {
        if {$port ni $::known_ports} { error "Unknown board port in set_property: $port" }
        foreach {property value} $properties { emit P $port $property $value }
    }
}
proc create_clock {args} {
    set period {}; set ports {}; set name {}
    for {set i 0} {$i < [llength $args]} {incr i} {
        set arg [lindex $args $i]
        switch -- $arg {
            -period { set period [lindex $args [incr i]] }
            -name { set name [lindex $args [incr i]] }
            -waveform { incr i }
            -add { }
            default {
                if {[string match -* $arg]} { error "Unsupported create_clock option: $arg" }
                lappend ports {*}$arg
            }
        }
    }
    foreach port $ports { emit C $port $period $name }
}
proc main {} {
    set target [file normalize $::env(HISION_CHECK_TARGET)]
    set cfg [source $target]
    dict for {key value} $cfg { emit T $key $value }
    foreach path [dict get $cfg xdc_files] {
        if {[file pathtype $path] ne "absolute"} { set path [file join [file dirname $target] $path] }
        emit X [file normalize $path]
        source $path
    }
}
set known_ports [split $::env(HISION_CHECK_PORTS) "\n"]
if {[catch {main} message]} { puts stderr $message; exit 1 }
'''


def require(condition, message):
    if not condition:
        raise ValueError(message)


def load_board():
    path = ROOT / "hardware/board.txt"
    pins = {}
    for number, line in enumerate(path.read_text().splitlines(), 1):
        fields = line.split()
        if not fields:
            continue
        require(len(fields) == 2, f"{path}:{number}: expected signal and pin")
        signal, pin = fields
        require(signal not in pins, f"Duplicate board.txt signal: {signal}")
        pins[signal] = pin
    return pins


def read_target_xdc(target, ports):
    env = os.environ.copy()
    env["HISION_CHECK_TARGET"] = str(target)
    env["HISION_CHECK_PORTS"] = "\n".join(ports)
    result = subprocess.run(["tclsh"], input=TCL_RECORDER, text=True, env=env,
                            stdout=subprocess.PIPE, stderr=subprocess.PIPE, check=False)
    require(result.returncode == 0, f"Tcl target/XDC evaluation failed: {result.stderr.strip()}")
    cfg, properties, clocks, files = {}, {}, {}, []
    for line in result.stdout.splitlines():
        fields = line.split("\t")
        kind = fields.pop(0)
        values = [base64.b64decode(value).decode() for value in fields]
        if kind == "T":
            cfg[values[0]] = values[1]
        elif kind == "P":
            port, key, value = values
            previous = properties.setdefault(port, {}).get(key)
            require(previous in (None, value), f"Conflicting {key} for {port}: {previous} / {value}")
            properties[port][key] = value
        elif kind == "C":
            port, period, _ = values
            require(port not in clocks, f"Duplicate primary clock constraint on {port}")
            clocks[port] = float(period)
        elif kind == "X":
            files.append(Path(values[0]))
        else:
            raise ValueError(f"Unexpected Tcl recorder output: {line}")
    require(files, "Target has no XDC files")
    return cfg, properties, clocks


def resolve(target, path):
    path = Path(path)
    return path if path.is_absolute() else target.parent / path


def read_ddr_pins(target):
    with (target.parent / "ddr-pins.csv").open(newline="") as stream:
        rows = list(csv.DictReader(stream))
    pins = {row["signal"]: row["pin"] for row in rows}
    require(len(rows) == len(pins) == len(set(pins.values())) == 115,
            "DDR CSV requires 115 distinct signals and package pins")
    expected = {f"ddr3_{stem}[{i}]" for stem, width in (
        ("dq", 64), ("dqs_p", 8), ("dqs_n", 8), ("dm", 8), ("addr", 15),
        ("ba", 3), ("ck_p", 1), ("ck_n", 1), ("cke", 1), ("cs_n", 1), ("odt", 1)
    ) for i in range(width)} | {"ddr3_reset_n", "ddr3_ras_n", "ddr3_cas_n", "ddr3_we_n"}
    require(set(pins) == expected, "DDR CSV signal set does not cover one complete 64-bit rank")
    return pins


def check(target):
    board = load_board()
    expected = {f"led[{i}]": board[f"LED{i + 1}"] for i in range(32)}
    expected.update(sys_clk_p=board["CLKP"], sys_clk_n=board["CLKN"], resetn=board["KEY1"],
                    uart_tx="D17", uart_rx="D18")
    require(board["KEY1"] == "D11", "The selected reset button must be board.txt KEY1 / D11")
    cfg, properties, clocks = read_target_xdc(target, expected)
    require(set(properties) == set(expected), "XDC does not constrain the full set of 37 board ports")
    actual = {port: properties[port].get("PACKAGE_PIN") for port in expected}
    require(actual == expected, "XDC PACKAGE_PIN mapping differs from board.txt / UART schematic: "
            + str({p: (actual[p], expected[p]) for p in expected if actual[p] != expected[p]}))
    require(len(set(actual.values())) == len(actual), "Multiple board ports share a package pin")
    for port in expected:
        standard = "DIFF_SSTL15" if port.startswith("sys_clk_") else "LVCMOS33"
        require(properties[port].get("IOSTANDARD") == standard,
                f"{port} IOSTANDARD must match the verified tutorial ({standard})")
    # An explicit primary constraint, if present, must match the oscillator.
    # The Clock Wizard can also supply the primary clock from its input metadata.
    require(not clocks or clocks == {"sys_clk_p": 5.0}, "Primary input clock must be 200 MHz / 5 ns")

    for key, value in {"part": "xc7k325tffg900-2", "vivado_version": "2023.2"}.items():
        require(cfg.get(key) == value, f"Target {key} must be {value}")
    for key, value in {"ddr_bytes": 0x80000000, "axi_clock_hz": 25000000,
                       "input_clock_hz": 200000000, "mig_ui_clock_hz": 200000000, "led_width": 32,
                       "ddr_data_width": 64, "led_active_low": 0, "uart_baud": 115200}.items():
        require(int(cfg[key], 0) == value, f"Target {key} must be {value}")
    for key in ("memory_provider_tcl", "mig_prj"):
        require(resolve(target, cfg[key]).is_file(), f"Missing {key}: {cfg[key]}")

    ddr = read_ddr_pins(target)
    require(not set(ddr.values()) & set(actual.values()), "DDR and board I/O package pins overlap")
    project = ET.parse(resolve(target, cfg["mig_prj"])).getroot()
    require(project.get("NoOfControllers") == "1", "Expected one MIG controller")
    require(project.findtext("TargetFPGA") == "xc7k325t-ffg900/-2", "MIG FPGA does not match target")
    for key in ("SystemClock", "ReferenceClock"):
        require(project.findtext(key) == "No Buffer", f"MIG {key} must use the internal clock source")
    require(project.findtext("SysResetPolarity") == "ACTIVE LOW", "MIG reset polarity mismatch")
    controllers = project.findall("Controller")
    require(len(controllers) == 1, "Expected exactly one MIG Controller element")
    controller = controllers[0]
    numbers = {key: int(controller.findtext(key)) for key in (
        "DataWidth", "DeepMemory", "RowAddress", "ColAddress", "BankAddress")}
    require(numbers == {"DataWidth": 64, "DeepMemory": 1, "RowAddress": 15,
                        "ColAddress": 10, "BankAddress": 3}, "MIG DDR geometry is not four x16 devices")
    capacity = (1 << (numbers["RowAddress"] + numbers["ColAddress"] + numbers["BankAddress"])) \
        * (numbers["DataWidth"] // 8) * numbers["DeepMemory"]
    require(capacity == int(cfg["ddr_bytes"], 0), "MIG geometry and target capacity differ")
    require(controller.findtext("PortInterface") == "AXI", "MIG must expose AXI")
    for key, value in {"C0_S_AXI_ADDR_WIDTH": 31, "C0_S_AXI_DATA_WIDTH": 64,
                       "C0_S_AXI_ID_WIDTH": 5, "C0_S_AXI_SUPPORTS_NARROW_BURST": 1}.items():
        require(int(controller.findtext(f"AXIParameters/{key}")) == value, f"MIG {key} must be {value}")
    require(float(controller.findtext("InputClkFreq")) == 100, "MIG system input must be 100 MHz")
    require(controller.findtext("PHYRatio") == "4:1", "MIG PHY ratio must be 4:1")
    ui_hz = 1e12 / float(controller.findtext("TimePeriod")) / 4
    require(ui_hz == int(cfg["mig_ui_clock_hz"], 0), "MIG XML and target UI frequencies differ")
    xml_rows = controller.findall("PinSelection/Pin")
    xml_pins = {pin.get("name"): pin.get("PADName") for pin in xml_rows}
    require(len(xml_rows) == len(xml_pins) == 115 and xml_pins == ddr,
            "MIG PinSelection differs from the 115-pin schematic CSV")
    print("PASS: board.txt / XDC: 32 LEDs, KEY1 reset, 200 MHz clock and UART pins")
    print("PASS: MIG / CSV: 115 unique DDR pins, no board-I/O conflicts")
    print("PASS: four x16 DDR devices / 2 GiB, AXI 64-bit / 31-bit address / 5-bit ID / narrow transfers")
    print("PASS: Vivado 2023.2 / XC7K325T, 25 MHz CPU, 100 MHz MIG input / 200 MHz UI")
    print("Static configuration checks only; Vivado and board validation remain required.")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("target", nargs="?", type=Path, default=DEFAULT_TARGET)
    args = parser.parse_args()
    try:
        check(args.target.resolve())
    except (ValueError, KeyError, OSError, TypeError, ET.ParseError) as error:
        print(f"FAIL: {error}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
