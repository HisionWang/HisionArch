// CPU RTL integration test. DDR and peripheral bus responses are behavioral;
// FPGA clocking, MIG and physical UART timing are not modeled here.
#include "Vcore_top.h"
#include "verilated.h"
#include "hision_soc_map.h"
#include <cstdint>
#include <cstdlib>
#include <deque>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
struct Bus {
    struct Burst {
        bool active = false;
        uint64_t address = 0;
        unsigned id = 0, len = 0, size = 0, beat = 0;
        uint64_t current() const { return address + (uint64_t(beat) << size); }
    } read, write;
    std::vector<uint8_t> ram = std::vector<uint8_t>(16 << 20);
    std::deque<uint8_t> input;
    std::string output;
    uint64_t mtime = 0, compare = UINT64_MAX;
    uint64_t timer_edges = 0, timer_writes = 0;
    uint64_t read_data = 0;
    bool disable_timer_irq = std::getenv("HISION_DISABLE_TIMER_IRQ") != nullptr;
    uint32_t gpio = 0;
    bool bvalid = false;
    unsigned bid = 0;
    static constexpr uint64_t clock_hz = 1000000;

    explicit Bus(const char *image) {
        std::ifstream file(image, std::ios::binary | std::ios::ate);
        if (!file || file.tellg() <= 0 || uint64_t(file.tellg()) > ram.size())
            throw std::runtime_error("missing, empty or oversized BIN");
        auto length = file.tellg();
        file.seekg(0);
        file.read(reinterpret_cast<char *>(ram.data()), length);
        if (!file) throw std::runtime_error("cannot read BIN");
        if (ram[0] == 0x7f && ram[1] == 'E' && ram[2] == 'L' && ram[3] == 'F')
            throw std::runtime_error("use raw BIN, not ELF");
    }
    uint64_t load(uint64_t address) const {
        address &= ~uint64_t(7);
        if (address >= HISION_DDR_BASE && address - HISION_DDR_BASE <= ram.size() - 8) {
            uint64_t value = 0;
            for (unsigned i = 0; i < 8; ++i)
                value |= uint64_t(ram[address - HISION_DDR_BASE + i]) << (8 * i);
            return value;
        }
        if (address == HISION_SYSCTRL_BASE + HISION_SYS_CLOCK_HZ_OFFSET) return clock_hz;
        if (address == HISION_SYSCTRL_BASE + HISION_SYS_ID_OFFSET) return HISION_SYS_ID;
        if (address == HISION_SYSCTRL_BASE + HISION_SYS_BOARD_IO_OFFSET) return 4;
        if (address == HISION_SYSCTRL_BASE + HISION_SYS_MTIME_OFFSET) return mtime;
        if (address == HISION_SYSCTRL_BASE + HISION_SYS_MTIMECMP_OFFSET) return compare;
        if (address == HISION_UART_BASE + HISION_UART_STATUS_OFFSET) return input.empty() ? 4 : 5;
        if (address == HISION_UART_BASE + HISION_UART_RX_OFFSET) return input.empty() ? 0 : input.front();
        if (address == HISION_GPIO_BASE + HISION_GPIO_DATA_OFFSET) return gpio;
        // Speculative CPU reads may precede a redirect. They must still complete.
        return 0;
    }
    static uint64_t merge(uint64_t old, uint64_t value, unsigned strobe) {
        for (unsigned i = 0; i < 8; ++i) {
            uint64_t mask = uint64_t(0xff) << (8 * i);
            if (strobe & (1u << i)) old = (old & ~mask) | (value & mask);
        }
        return old;
    }
    void store(uint64_t address, uint64_t value, unsigned strobe) {
        address &= ~uint64_t(7);
        if (address >= HISION_DDR_BASE && address - HISION_DDR_BASE <= ram.size() - 8) {
            for (unsigned i = 0; i < 8; ++i)
                if (strobe & (1u << i)) ram[address - HISION_DDR_BASE + i] = value >> (8 * i);
        } else if (address == HISION_SYSCTRL_BASE + HISION_SYS_MTIMECMP_OFFSET) {
            compare = merge(compare, value, strobe);
            ++timer_writes;
        } else if (address == HISION_GPIO_BASE + HISION_GPIO_DATA_OFFSET) {
            if (strobe != 0x0f) throw std::runtime_error("GPIO requires a 32-bit write");
            gpio = merge(gpio, value, strobe);
        } else if (address == HISION_UART_BASE + HISION_UART_TX_OFFSET && (strobe & 1)) {
            if (strobe != 0x0f) throw std::runtime_error("UART requires a 32-bit write");
            char ch = value & 0xff;
            output += ch;
            std::cout.put(ch).flush();
        } else if (address == HISION_UART_BASE + HISION_UART_CONTROL_OFFSET) {
            if (strobe != 0x0f) throw std::runtime_error("UART requires a 32-bit write");
            if ((strobe & 1) && (value & 2)) input.clear();
        } else if (address < HISION_SYSCTRL_BASE || address >= HISION_UART_BASE + 0x10000) {
            throw std::runtime_error("write outside DDR/peripherals");
        }
    }
    static Burst request(uint64_t address, unsigned id, unsigned len, unsigned size, unsigned kind) {
        if (size > 3 || (kind != 1 && len != 0)) throw std::runtime_error("unsupported AXI burst");
        return {true, address, id, len, size, 0};
    }
    void drive(Vcore_top &top) const {
        top.arready = !read.active;
        top.rvalid = read.active;
        top.rid = read.id;
        top.rdata = read_data;
        top.rlast = read.active && read.beat == read.len;
        top.rresp = top.ruser = 0;
        top.awready = !write.active && !bvalid;
        top.wready = write.active && !bvalid;
        top.bvalid = bvalid;
        top.bid = bid;
        top.bresp = top.buser = 0;
        top.intrpt = (!disable_timer_irq && mtime >= compare) ? 2 : 0;
    }
    void accept(const Vcore_top &top) {
        if (top.rvalid && top.rready) {
            if ((read.current() & ~uint64_t(7)) == HISION_UART_BASE + HISION_UART_RX_OFFSET && !input.empty())
                input.pop_front();
            if (read.beat == read.len) read.active = false;
            else { ++read.beat; read_data = load(read.current()); }
        }
        if (top.arvalid && top.arready) {
            read = request(top.araddr, top.arid, top.arlen, top.arsize, top.arburst);
            read_data = load(read.current());
        }
        if (top.bvalid && top.bready) bvalid = false;
        if (top.awvalid && top.awready)
            write = request(top.awaddr, top.awid, top.awlen, top.awsize, top.awburst);
        if (top.wvalid && top.wready) {
            if (bool(top.wlast) != (write.beat == write.len)) throw std::runtime_error("incorrect AXI WLAST");
            store(write.current(), top.wdata, top.wstrb);
            if (top.wlast) { write.active = false; bvalid = true; bid = write.id; }
            else ++write.beat;
        }
        if (mtime < compare && mtime + 1 >= compare) ++timer_edges;
        ++mtime;
    }
};
}

int main(int argc, char **argv) {
    try {
        if (argc < 2 || argc > 4) throw std::runtime_error("Usage: soc-emu BIN [max-cycles=10000000] [expected-text]");
        uint64_t limit = argc > 2 ? std::stoull(argv[2]) : 10000000;
        std::string expected = argc > 3 ? argv[3] : "RTTHREAD_SELFTEST PASS";
        unsigned expected_count = std::getenv("HISION_EXPECT_COUNT") ? std::stoul(std::getenv("HISION_EXPECT_COUNT")) : 1;
        if (expected.empty() || !expected_count) throw std::runtime_error("expected text/count must be nonempty");
        const char *uart_input = std::getenv("HISION_UART_INPUT");
        std::string uart_after = std::getenv("HISION_UART_AFTER") ? std::getenv("HISION_UART_AFTER") : "rt-thread> ";
        bool input_sent = false;
        VerilatedContext context;
        context.randReset(2);
        context.randSeed(1);
        Vcore_top top(&context);
        Bus bus(argv[1]);
        top.aresetn = 0;
        top.break_point = top.infor_flag = top.reg_num = 0;
        for (unsigned i = 0; i < 8; ++i) {
            top.aclk = 0; bus.drive(top); top.eval(); context.timeInc(1);
            top.aclk = 1; top.eval(); context.timeInc(1);
        }
        top.aresetn = 1;
        uint64_t last_pc = 0;
        for (uint64_t cycle = 0; cycle < limit && !context.gotFinish(); ++cycle) {
            // Sample the combinational READY/VALID handshake before the edge,
            // as a synchronous AXI slave does, then update state on that edge.
            top.aclk = 0; bus.drive(top); top.eval(); context.timeInc(1);
            bus.accept(top);
            top.aclk = 1; top.eval(); context.timeInc(1);
            if (top.commit_valid_0) last_pc = top.commit_pc_0;
            if (bus.output.find("FAIL") != std::string::npos || bus.output.find("PANIC") != std::string::npos)
                throw std::runtime_error("firmware reported failure");
            if (uart_input && !input_sent && bus.output.find(uart_after) != std::string::npos) {
                for (const char *ch = uart_input; *ch; ++ch) bus.input.push_back(*ch);
                input_sent = true;
            }
            unsigned matches = 0;
            for (size_t pos = 0; (pos = bus.output.find(expected, pos)) != std::string::npos; pos += expected.size()) ++matches;
            if (matches >= expected_count) {
                std::cout << "\nSOC_RTL_PASS cycles=" << cycle << " timer_edges=" << bus.timer_edges
                          << " timer_writes=" << bus.timer_writes << '\n';
                top.final();
                return 0;
            }
            if (cycle + 1 == limit)
                std::cerr << "\nSOC_RTL_TIMEOUT pc=0x" << std::hex << last_pc << std::dec
                          << " timer_edges=" << bus.timer_edges << " timer_writes=" << bus.timer_writes << '\n';
        }
        top.final();
        return 2;
    } catch (const std::exception &error) {
        std::cerr << "SOC_RTL_ERROR: " << error.what() << '\n';
        return 1;
    }
}
