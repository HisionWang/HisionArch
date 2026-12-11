# XC7K325T V2.1: board.txt I/O numbering and the user's validated DDR tutorial.
# The complete four-device DDR rank is exposed at 0x80000000..0xffffffff.
return [dict create \
    name xc7k325t-v2.1 \
    part xc7k325tffg900-2 \
    vivado_version 2023.2 \
    input_clock_hz 200000000 \
    axi_clock_hz 25000000 \
    mig_ui_clock_hz 200000000 \
    ddr_bytes 0x80000000 \
    ddr_data_width 64 \
    led_width 32 \
    led_active_low 0 \
    uart_baud 9600 \
    xdc_files {board.xdc} \
    implementation_xdc_files {clocking_impl.xdc} \
    memory_provider_tcl memory.tcl \
    mig_prj mig.prj \
    validation_script ../../tests/check_xc7k325t.py \
]
