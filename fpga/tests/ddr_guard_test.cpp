#include "Vhision_ddr_guard.h"
#include "verilated.h"
#include <cstdint>
#include <iostream>
#include <stdexcept>

struct Bench {
  Vhision_ddr_guard dut;
  uint64_t time = 0;

  Bench() {
    dut.ui_clk = dut.cpu_clk = 0;
    dut.board_resetn = dut.cpu_resetn = 0;
    dut.ui_reset = 1;
    dut.calibrated_ui = 0;
    dut.eval();
  }
  ~Bench() { dut.final(); }
  // Half-nanosecond steps: 200 MHz MIG UI and 25 MHz fabric.
  void tick() {
    ++time;
    if (time % 5 == 0) dut.ui_clk = !dut.ui_clk;
    if (time % 40 == 0) dut.cpu_clk = !dut.cpu_clk;
    dut.eval();
  }
  void ui_edges(unsigned count) {
    while (count) {
      bool previous = dut.ui_clk;
      tick();
      if (!previous && dut.ui_clk) --count;
    }
  }
  void cpu_edges(unsigned count) {
    while (count) {
      bool previous = dut.cpu_clk;
      tick();
      if (!previous && dut.cpu_clk) --count;
    }
  }
  void cpu_falling_edge() {
    bool previous;
    do { previous = dut.cpu_clk; tick(); } while (!(previous && !dut.cpu_clk));
  }
  void expect(bool condition, const char *message) {
    if (!condition) throw std::runtime_error(message);
  }
  void release_without_calibration() {
    dut.board_resetn = 1;
    dut.ui_reset = 0;
    dut.calibrated_ui = 0;
    dut.cpu_resetn = 1;
    dut.eval();
    cpu_edges(8);
    expect(!dut.fault_request, "Initial DDR training must not keep the JTAG fabric in reset");
    expect(!dut.calibrated_cpu, "DDR must not appear ready before calibration");
  }
  void calibrate() {
    dut.calibrated_ui = 1;
    dut.eval();
    cpu_edges(2);
    expect(!dut.calibrated_cpu, "Calibration crossed into CPU domain too early");
    cpu_edges(1);
    expect(dut.calibrated_cpu, "Calibration did not cross into CPU domain");
    expect(!dut.fault_request, "First successful calibration caused a fault");
  }
  void board_reset() {
    dut.board_resetn = 0;
    dut.cpu_resetn = 0;
    dut.ui_reset = 1;
    dut.calibrated_ui = 0;
    dut.eval();
    expect(!dut.calibrated_cpu, "CPU reset did not clear readiness asynchronously");
    ui_edges(8);
  }
};

int main(int argc, char **argv) {
  Verilated::commandArgs(argc, argv);
  try {
    Bench b;
    b.ui_edges(8);
    b.expect(b.dut.fault_request, "Initial MIG UI reset must request fabric reset");
    b.release_without_calibration();
    b.calibrate();

    // A one-UI-cycle loss can be shorter than a fabric clock period. It must
    // still be captured in the UI domain and held until an actual board reset.
    b.cpu_falling_edge();
    b.dut.calibrated_ui = 0;
    b.dut.eval();
    b.ui_edges(1);
    b.expect(b.dut.fault_request, "A short calibration loss was not captured");
    b.dut.calibrated_ui = 1;
    b.dut.cpu_resetn = 0;  // Model the reset controller's assertion.
    b.dut.eval();
    b.expect(!b.dut.calibrated_cpu, "Fabric reset did not clear synchronized readiness");
    b.cpu_edges(8);
    b.expect(b.dut.fault_request, "Restored calibration or CPU reset incorrectly cleared the fault");

    b.board_reset();
    b.release_without_calibration();
    b.calibrate();

    // Resetting the controller after it has been calibrated must also remain
    // fatal after ui_reset falls, even when init_calib_complete remains high.
    b.dut.ui_reset = 1;
    b.dut.eval();
    b.expect(b.dut.fault_request, "MIG UI reset did not immediately request fabric reset");
    b.ui_edges(2);
    b.dut.ui_reset = 0;
    b.dut.cpu_resetn = 0;
    b.dut.eval();
    b.cpu_edges(8);
    b.expect(b.dut.fault_request, "Post-calibration UI reset was not latched");

    // A board reset must clear the latch even before either clock advances.
    b.dut.board_resetn = 0;
    b.dut.calibrated_ui = 0;
    b.dut.eval();
    b.expect(!b.dut.fault_request, "Board reset failed to clear the fault with clocks stopped");
    b.expect(!b.dut.calibrated_cpu, "Readiness survived board/fabric reset");
    b.release_without_calibration();
    b.calibrate();
    std::cout << "DDR guard simulation PASS: initial training, CDC readiness, short calibration loss, "
                 "UI reset, sticky recovery and board-reset recalibration\n";
    return 0;
  } catch (const std::exception &error) {
    std::cerr << "DDR guard simulation FAIL: " << error.what() << '\n';
    return 1;
  }
}
