// Board-level DDR readiness and recovery. A lost calibration invalidates every
// outstanding AXI transaction, so require a board reset before resuming traffic.
module hision_ddr_guard (
  (* X_INTERFACE_INFO = "xilinx.com:signal:clock:1.0 ui_clk CLK" *)
  input wire ui_clk,
  (* X_INTERFACE_INFO = "xilinx.com:signal:clock:1.0 cpu_clk CLK" *)
  input wire cpu_clk,
  (* X_INTERFACE_INFO = "xilinx.com:signal:reset:1.0 board_resetn RST", X_INTERFACE_PARAMETER = "XIL_INTERFACENAME board_resetn, POLARITY ACTIVE_LOW" *)
  input wire board_resetn,
  (* X_INTERFACE_INFO = "xilinx.com:signal:reset:1.0 cpu_resetn RST", X_INTERFACE_PARAMETER = "XIL_INTERFACENAME cpu_resetn, POLARITY ACTIVE_LOW" *)
  input wire cpu_resetn,
  input wire ui_reset,
  input wire calibrated_ui,
  (* X_INTERFACE_INFO = "xilinx.com:signal:reset:1.0 fault_request RST", X_INTERFACE_PARAMETER = "XIL_INTERFACENAME fault_request, POLARITY ACTIVE_HIGH" *)
  output wire fault_request,
  output wire calibrated_cpu
);
  (* ASYNC_REG = "TRUE" *) reg [2:0] board_reset_ui;
  (* ASYNC_REG = "TRUE" *) reg [2:0] calibrated_sync;
  reg calibration_seen;
  reg calibration_lost;

  // Do not clear calibration_seen with ui_reset: a controller reset after the
  // first calibration must reset the complete AXI path, including its source.
  always @(posedge ui_clk or negedge board_resetn) begin
    if (!board_resetn) board_reset_ui <= 3'b000;
    else board_reset_ui <= {board_reset_ui[1:0], 1'b1};
  end
  always @(posedge ui_clk or negedge board_resetn) begin
    if (!board_resetn) begin
      calibration_seen <= 1'b0;
      calibration_lost <= 1'b0;
    end else if (!board_reset_ui[2]) begin
      calibration_seen <= 1'b0;
      calibration_lost <= 1'b0;
    end else begin
      if (calibrated_ui) calibration_seen <= 1'b1;
      if (calibration_seen && (!calibrated_ui || ui_reset))
        calibration_lost <= 1'b1;
    end
  end
  // Initial calibration does not assert this fault. JTAG can inspect sysctrl
  // while memory is training, once the MIG's UI reset has been released.
  assign fault_request = ui_reset || calibration_lost;

  always @(posedge cpu_clk or negedge cpu_resetn) begin
    if (!cpu_resetn) calibrated_sync <= 3'b000;
    else calibrated_sync <= {calibrated_sync[1:0], calibrated_ui};
  end
  assign calibrated_cpu = calibrated_sync[2];
endmodule
