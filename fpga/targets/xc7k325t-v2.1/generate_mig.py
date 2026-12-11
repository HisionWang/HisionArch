#!/usr/bin/env python3
"""Reproduce the 64-bit MIG input from the verified tutorial and board pin map.

Source: Wang Hao's ninth Loongson/JYD competition notes, pp. 55-63.
The 16-bit example is widened to four x16 devices (2 GiB). AXI is 64-bit
with narrow transfers enabled for the 32-bit JTAG master. Vivado must still
validate the resulting MIG configuration and physical pin placement.
"""
import argparse
import csv
from pathlib import Path
import xml.etree.ElementTree as ET


def generate(directory):
    project = ET.Element('Project', NoOfControllers='1')

    def field(parent, tag, value, **attributes):
        ET.SubElement(parent, tag, attributes).text = str(value)

    for key, value in {
        'ModuleName': 'hision_ddr3',
        'dci_inouts_inputs': '1', 'dci_inputs': '1',
        'Debug_En': 'OFF', 'DataDepth_En': '1024', 'LowPower_En': 'ON',
        'XADC_En': 'Enabled', 'TargetFPGA': 'xc7k325t-ffg900/-2',
        'Version': '4.2', 'SystemClock': 'No Buffer',
        'ReferenceClock': 'No Buffer', 'SysResetPolarity': 'ACTIVE LOW',
        'BankSelectionFlag': 'FALSE', 'InternalVref': '0',
        'dci_hr_inouts_inputs': '50 Ohms', 'dci_cascade': '0',
    }.items():
        field(project, key, value)

    controller = ET.SubElement(project, 'Controller', number='0')
    for key, value in {
        'MemoryDevice': 'DDR3_SDRAM/Components/MT41K256M16XX-125',
        'TimePeriod': '1250', 'VccAuxIO': '2.0V', 'PHYRatio': '4:1',
        'InputClkFreq': '100', 'UIExtraClocks': '0', 'MMCM_VCO': '800',
        'MMCMClkOut0': '1.000', 'MMCMClkOut1': '1', 'MMCMClkOut2': '1',
        'MMCMClkOut3': '1', 'MMCMClkOut4': '1',
        'DataWidth': '64', 'DeepMemory': '1', 'DataMask': '1',
        'ECC': 'Disabled', 'Ordering': 'Normal', 'CustomPart': 'FALSE',
        'NewPartName': '', 'RowAddress': '15', 'ColAddress': '10',
        'BankAddress': '3', 'MemoryVoltage': '1.5V',
        'UserMemoryAddressMap': 'BANK_ROW_COLUMN',
    }.items():
        field(controller, key, value)

    selection = ET.SubElement(controller, 'PinSelection')
    with (directory / 'ddr-pins.csv').open(newline='') as stream:
        rows = list(csv.DictReader(stream))
    if len(rows) != 115 or len({row['pin'] for row in rows}) != 115:
        raise ValueError('Expected 115 distinct DDR package pins')
    for row in rows:
        name = row['signal']
        if name.startswith('ddr3_dqs_'):
            standard = 'DIFF_SSTL15_T_DCI'
        elif name.startswith('ddr3_dq['):
            standard = 'SSTL15_T_DCI'
        elif name.startswith('ddr3_ck_'):
            standard = 'DIFF_SSTL15'
        elif name == 'ddr3_reset_n':
            standard = 'LVCMOS15'
        else:
            standard = 'SSTL15'
        ET.SubElement(selection, 'Pin', VCCAUX_IO='2.0', IOSTANDARD=standard,
                      PADName=row['pin'], SLEW='', name=name, IN_TERM='')

    control = ET.SubElement(controller, 'System_Control')
    for name in ('sys_rst', 'init_calib_complete', 'tg_compare_error'):
        ET.SubElement(control, 'Pin', PADName='No connect', Bank='Select Bank', name=name)
    timing = ET.SubElement(controller, 'TimingParameters')
    # MT41K256M16XX-125 timing values from the MIG memory-part database.
    ET.SubElement(timing, 'Parameters', twtr='7.5', trrd='7.5', trefi='7.8',
                  tfaw='40', trtp='7.5', tcke='5', trfc='260', trp='13.75',
                  tras='35', trcd='13.75')
    registers = [
        ('mrBurstLength', 'Burst Length', '8 - Fixed'),
        ('mrBurstType', 'Read Burst Type and Length', 'Sequential'),
        ('mrCasLatency', 'CAS Latency', '11'),
        ('mrMode', 'Mode', 'Normal'), ('mrDllReset', 'DLL Reset', 'No'),
        ('mrPdMode', 'DLL control for precharge PD', 'Slow Exit'),
        ('emrDllEnable', 'DLL Enable', 'Enable'),
        ('emrOutputDriveStrength', 'Output Driver Impedance Control', 'RZQ/7'),
        ('emrMirrorSelection', 'Address Mirroring', 'Disable'),
        ('emrCSSelection', 'Controller Chip Select Pin', 'Enable'),
        ('emrRTT', 'RTT (nominal) - On Die Termination (ODT)', 'RZQ/4'),
        ('emrPosted', 'Additive Latency (AL)', '0'),
        ('emrOCD', 'Write Leveling Enable', 'Disabled'),
        ('emrDQS', 'TDQS enable', 'Enabled'),
        ('emrRDQS', 'Qoff', 'Output Buffer Enabled'),
        ('mr2PartialArraySelfRefresh', 'Partial-Array Self Refresh', 'Full Array'),
        ('mr2CasWriteLatency', 'CAS write latency', '8'),
        ('mr2AutoSelfRefresh', 'Auto Self Refresh', 'Enabled'),
        ('mr2SelfRefreshTempRange', 'High Temparature Self Refresh Rate', 'Normal'),
        ('mr2RTTWR', 'RTT_WR - Dynamic On Die Termination (ODT)', 'Dynamic ODT off'),
    ]
    for tag, label, value in registers:
        field(controller, tag, value, name=label)
    field(controller, 'PortInterface', 'AXI')
    axi = ET.SubElement(controller, 'AXIParameters')
    for key, value in {
        'C0_C_RD_WR_ARB_ALGORITHM': 'TDM',
        'C0_S_AXI_ADDR_WIDTH': '31', 'C0_S_AXI_DATA_WIDTH': '64',
        # Four CPU ID bits plus the 2-master interconnect's routing bit.
        'C0_S_AXI_ID_WIDTH': '5', 'C0_S_AXI_SUPPORTS_NARROW_BURST': '1',
    }.items():
        field(axi, key, value)
    ET.indent(project, space='    ')
    return ('<?xml version="1.0" encoding="UTF-8"?>\n'
            '<!-- Generated by generate_mig.py; validate/regenerate with Vivado 2023.2 MIG. -->\n'
            + ET.tostring(project, encoding='unicode') + '\n')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--check', action='store_true', help='Check the checked-in MIG file without writing it')
    args = parser.parse_args()
    directory = Path(__file__).resolve().parent
    output = directory / 'mig.prj'
    expected = generate(directory)
    if args.check:
        if not output.is_file() or output.read_text() != expected:
            parser.error('mig.prj differs from the board configuration; run generate_mig.py')
        print('MIG input matches the 64-bit board configuration')
    else:
        output.write_text(expected)
        print(output)


if __name__ == '__main__':
    main()
