#include "Vhision_sysctrl.h"
#include "Vhision_sysctrl___024root.h"
#include "hision_soc_map.h"
#include "verilated.h"
#include <cstdint>
#include <iostream>
#include <stdexcept>

struct Bench {
    Vhision_sysctrl dut;
    uint64_t elapsed = 0;

    static void expect(bool condition, const char *message) {
        if (!condition) throw std::runtime_error(message);
    }
    Bench() {
        dut.aclk = dut.aresetn = 0;
        dut.calibrated = 1;
        dut.cpu_in_reset = 1;
        dut.bus_busy = dut.bus_error = 0;
        dut.s_axi_awaddr = dut.s_axi_wdata = dut.s_axi_araddr = 0;
        dut.s_axi_awprot = dut.s_axi_arprot = dut.s_axi_wstrb = 0;
        dut.s_axi_awvalid = dut.s_axi_wvalid = dut.s_axi_arvalid = 0;
        dut.s_axi_bready = dut.s_axi_rready = 0;
        reset();
    }
    ~Bench() { dut.final(); }
    void tick(unsigned count = 1) {
        while (count--) {
            dut.aclk = 0;
            dut.eval();
            dut.aclk = 1;
            dut.eval();
            elapsed = dut.aresetn ? elapsed + 1 : 0;
            dut.aclk = 0;
            dut.eval();
        }
    }
    void reset() {
        dut.aresetn = 0;
        tick(2);
        expect(!dut.timer_interrupt, "System reset did not mask the timer");
        expect(!dut.run_requested, "System reset did not clear RUN");
        expect(!dut.s_axi_bvalid && !dut.s_axi_rvalid, "System reset left an AXI response pending");
        dut.aresetn = 1;
        dut.eval();
    }
    uint64_t read(uint64_t offset, unsigned stall = 0, unsigned response = 0) {
        dut.s_axi_araddr = HISION_SYSCTRL_BASE + offset;
        dut.s_axi_arvalid = 1;
        dut.s_axi_rready = 0;
        dut.eval();
        expect(dut.s_axi_arready, "Read address was not accepted on an idle channel");
        const auto snapshot = elapsed;
        tick();
        dut.s_axi_arvalid = 0;
        dut.eval();
        expect(dut.s_axi_rvalid, "Read address did not produce a response");
        expect(dut.s_axi_rresp == response, "Incorrect AXI read response");
        const uint64_t value = dut.s_axi_rdata;
        if (offset == HISION_SYS_MTIME_OFFSET)
            expect(value == snapshot, "mtime was not sampled on the AR handshake");
        for (unsigned i = 0; i < stall; ++i) {
            // Try to present a second address while the first response stalls.
            dut.s_axi_arvalid = 1;
            dut.s_axi_araddr = HISION_SYSCTRL_BASE + HISION_SYS_ID_OFFSET;
            dut.eval();
            expect(!dut.s_axi_arready, "A second read was accepted while R was stalled");
            tick();
            expect(dut.s_axi_rvalid && dut.s_axi_rdata == value && dut.s_axi_rresp == response,
                   "Read response changed under backpressure");
        }
        dut.s_axi_arvalid = 0;
        dut.s_axi_rready = 1;
        tick();
        dut.s_axi_rready = 0;
        dut.eval();
        expect(!dut.s_axi_rvalid, "Read response did not retire");
        return value;
    }
    // order: -1 = W before AW, 0 = simultaneous, 1 = AW before W.
    void write(uint64_t offset, uint64_t value, unsigned strobe = 0xff,
               int order = 0, unsigned response = 0) {
        dut.s_axi_awaddr = HISION_SYSCTRL_BASE + offset;
        dut.s_axi_wdata = value;
        dut.s_axi_wstrb = strobe;
        dut.s_axi_bready = 0;
        dut.s_axi_awvalid = order >= 0;
        dut.s_axi_wvalid = order <= 0;
        dut.eval();
        expect(dut.s_axi_awready && dut.s_axi_wready, "Write channels were not idle");
        tick();
        dut.s_axi_awvalid = dut.s_axi_wvalid = 0;
        if (order != 0) {
            tick(3);
            expect(!dut.s_axi_bvalid, "Incomplete write generated a response");
            expect(order > 0 ? !dut.s_axi_awready : !dut.s_axi_wready,
                   "The pending write channel was not held");
            dut.s_axi_awvalid = order < 0;
            dut.s_axi_wvalid = order > 0;
            tick();
            dut.s_axi_awvalid = dut.s_axi_wvalid = 0;
        }
        // Captured AW/W become a completed write on the following edge.
        tick();
        expect(dut.s_axi_bvalid && dut.s_axi_bresp == response, "Incorrect AXI write response");
        for (unsigned i = 0; i < 4; ++i) {
            tick();
            expect(dut.s_axi_bvalid && dut.s_axi_bresp == response,
                   "Write response changed under backpressure");
            expect(!dut.s_axi_awready && !dut.s_axi_wready,
                   "A new write was accepted while B was stalled");
        }
        dut.s_axi_bready = 1;
        tick();
        dut.s_axi_bready = 0;
        dut.eval();
        expect(!dut.s_axi_bvalid, "Write response did not retire");
    }
    // Only used to skip 2^32 idle cycles before exercising the real incrementer,
    // AXI read path and comparator across the low-word carry boundary.
    void advance_to_carry() {
        elapsed = UINT64_C(0xfffffff8);
        dut.rootp->hision_sysctrl__DOT__mtime = elapsed;
        dut.eval();
    }
};

int main(int argc, char **argv) {
    Verilated::commandArgs(argc, argv);
    try {
        Bench b;
        b.expect(b.read(HISION_SYS_MTIME_OFFSET) == 0, "mtime did not reset to zero");
        b.expect(b.read(HISION_SYS_MTIMECMP_OFFSET) == UINT64_MAX, "mtimecmp reset value is incorrect");
        b.expect(b.read(HISION_SYS_ID_OFFSET) == HISION_SYS_ID, "ID register regressed");
        b.expect(b.read(HISION_SYS_CLOCK_HZ_OFFSET) == 25000000, "Clock register regressed");
        b.expect(b.read(HISION_SYS_BOARD_IO_OFFSET) == 0x104, "Board IO register regressed");
        b.read(HISION_SYS_MTIME_OFFSET, 11);

        b.write(HISION_SYS_MTIMECMP_OFFSET, UINT64_C(0x0123456789abcdef), 0xff, 1);
        b.expect(b.read(HISION_SYS_MTIMECMP_OFFSET) == UINT64_C(0x0123456789abcdef),
                 "64-bit compare value was truncated");
        b.write(HISION_SYS_MTIMECMP_OFFSET, UINT64_C(0xfedcba9876543210), 0xa5, -1);
        b.expect(b.read(HISION_SYS_MTIMECMP_OFFSET) == UINT64_C(0xfe23ba678954cd10),
                 "Compare byte strobes did not preserve disabled lanes");
        b.write(HISION_SYS_MTIMECMP_OFFSET, 0, 0);
        b.expect(b.read(HISION_SYS_MTIMECMP_OFFSET) == UINT64_C(0xfe23ba678954cd10),
                 "Zero WSTRB changed the compare value");
        b.expect(!b.dut.timer_interrupt, "A future 64-bit compare value raised the interrupt");

        b.write(HISION_SYS_MTIME_OFFSET, 0, 0xff, 0, 2);
        b.read(HISION_SYS_MTIME_OFFSET);
        b.read(0x40, 2, 2);
        b.write(0x40, 0, 0xff, 0, 2);

        auto deadline = b.elapsed + 80;
        b.write(HISION_SYS_MTIMECMP_OFFSET, deadline);
        while (b.elapsed < deadline) {
            b.expect(!b.dut.timer_interrupt, "Timer fired before the programmed deadline");
            b.tick();
        }
        b.expect(b.dut.timer_interrupt, "Timer did not fire at mtime == mtimecmp");
        b.tick(3);
        b.expect(b.dut.timer_interrupt, "Timer interrupt was not level sensitive");
        b.write(HISION_SYS_MTIMECMP_OFFSET, b.elapsed + 100);
        b.expect(!b.dut.timer_interrupt, "Rearming compare did not clear the interrupt");
        b.write(HISION_SYS_MTIMECMP_OFFSET, 0);
        b.expect(b.dut.timer_interrupt, "A past deadline did not assert the interrupt");
        b.write(HISION_SYS_MTIMECMP_OFFSET, UINT64_C(0x100000000));
        b.expect(!b.dut.timer_interrupt, "The comparator discarded the high 32 bits");

        b.write(HISION_SYS_MTIMECMP_OFFSET, UINT64_C(0x100000004));
        b.advance_to_carry();
        b.read(HISION_SYS_MTIME_OFFSET);
        while (b.elapsed < UINT64_C(0x100000004)) {
            b.expect(!b.dut.timer_interrupt, "Timer fired early across the low-word carry");
            b.tick();
        }
        b.expect(b.dut.timer_interrupt, "Timer failed across the low-word carry");
        b.expect(b.read(HISION_SYS_MTIME_OFFSET) == UINT64_C(0x100000004),
                 "mtime did not carry into its high 32 bits");

        b.write(HISION_SYS_CONTROL_OFFSET, 1);
        b.expect(b.dut.run_requested, "RUN register regressed");
        b.write(HISION_SYS_SCRATCH_OFFSET, UINT64_C(0x1122334455667788));
        b.expect(b.read(HISION_SYS_SCRATCH_OFFSET) == UINT64_C(0x1122334455667788),
                 "Scratch register regressed");
        b.dut.cpu_in_reset = 0;
        b.tick(3);
        b.dut.cpu_in_reset = 1;
        b.tick(3);
        b.expect(b.dut.timer_interrupt, "CPU-only reset cleared the pending interrupt");
        b.expect(b.read(HISION_SYS_MTIMECMP_OFFSET) == UINT64_C(0x100000004),
                 "CPU-only reset changed mtimecmp");
        b.read(HISION_SYS_MTIME_OFFSET);
        b.expect(b.read(HISION_SYS_STATUS_OFFSET) == 0xb, "Status bits regressed");

        b.reset();
        b.expect(b.read(HISION_SYS_MTIME_OFFSET) == 0, "System reset did not restart mtime");
        b.expect(b.read(HISION_SYS_MTIMECMP_OFFSET) == UINT64_MAX, "System reset did not reset compare");
        b.expect(b.read(HISION_SYS_SCRATCH_OFFSET) == 0, "System reset did not clear scratch");
        std::cout << "SYSCTRL timer simulation PASS: AXI split writes/backpressure, 64-bit timer/compare, "
                     "byte strobes, deadline/clear, low-word carry, CPU/system reset and register regression\n";
        return 0;
    } catch (const std::exception &error) {
        std::cerr << "SYSCTRL timer simulation FAIL: " << error.what() << '\n';
        return 1;
    }
}
