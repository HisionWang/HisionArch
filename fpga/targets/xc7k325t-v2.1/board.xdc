# Board-facing signals only. MIG generates its own DDR pin/timing constraints.
# CLKP/CLKN, KEY1 and LED numbering come from hardware/board.txt.
# The verified tutorial specifies the DDR/Bank33 supply as 1.5 V.
set_property -dict {PACKAGE_PIN AD12 IOSTANDARD DIFF_SSTL15} [get_ports sys_clk_p]
set_property -dict {PACKAGE_PIN AD11 IOSTANDARD DIFF_SSTL15} [get_ports sys_clk_n]
# Clock Wizard supplies the 200 MHz primary-clock constraint from its input
# metadata; do not create a second clock on the same port here.

# KEY1: active-low push button. The board supplies its pull-up resistor.
set_property -dict {PACKAGE_PIN D11 IOSTANDARD LVCMOS33} [get_ports resetn]

# FPGA TX -> CP2104 RXD; FPGA RX <- CP2104 TXD (schematic pages 4 and 12).
set_property -dict {PACKAGE_PIN D17 IOSTANDARD LVCMOS33} [get_ports uart_tx]
set_property -dict {PACKAGE_PIN D18 IOSTANDARD LVCMOS33} [get_ports uart_rx]

# LED1..LED32 in board.txt map to software bits 0..31, active high.
set led_pins {G24 E24 C24 E25 C26 F26 G25 E29 G23 E23 D24 C25 D26 C29 E28 G28 F12 F23 D23 F25 E26 D28 C30 E30 A23 B23 B24 A25 B25 A26 A27 B27}
for {set i 0} {$i < [llength $led_pins]} {incr i} {
    set_property -dict [list PACKAGE_PIN [lindex $led_pins $i] IOSTANDARD LVCMOS33] \
        [get_ports [format {led[%d]} $i]]
}
