/*
:name: sva_future_goto_late
:description: functions of the next global tick in one place of a property, against the Annex F oracle
:tags: proc assert
:type: simulation
:lrm: 1800-2023 14.14 16.9.4 F.5
:oracle: spec
:spec_check: ai
:fourstate: yes
:nondeterministic: no
:generator: gen_sva_future_matrix.py@1
:top_module: top
:expected_stdout: @sva_future_goto_late.expected
*/
module top;
  bit g, c, d, b, r;
  logic a;
  logic [1:0] v;
  int t;
  global clocking @(posedge g); endclocking
  assert property (@(posedge c) b |=> $changing_gclk(v)[->1] ##1 b) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic logic [7:0] trace [56] = '{
      8'b001100z1, 8'b01111000, 8'b001111x0, 8'b01011100, 8'b00111100, 8'b001111z1, 8'b01001x00,
      8'b010011xx, 8'b001111z0, 8'b01111101, 8'b01101x1z, 8'b000110zz, 8'b01011011, 8'b01011010,
      8'b0110100x, 8'b01011z10, 8'b0111110z, 8'b00111000, 8'b01010100, 8'b00101z01, 8'b00010100,
      8'b01101100, 8'b01111110, 8'b00101111, 8'b011110x1, 8'b00011110, 8'b00000101, 8'b00111011,
      8'b00011110, 8'b00111101, 8'b01101111, 8'b00111000, 8'b01101111, 8'b01111xz1, 8'b00011100,
      8'b010101z0, 8'b00101100, 8'b011110z1, 8'b00100100, 8'b011110z1, 8'b01101100, 8'b0110101z,
      8'b01101z00, 8'b01011z0x, 8'b00010000, 8'b000100xx, 8'b00111z11, 8'b00101011, 8'b001111z0,
      8'b00101x10, 8'b00010010, 8'b01111010, 8'b01111111, 8'b00001011, 8'b00111101, 8'b00111110};
    {b, a, v} = trace[0][3:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][7];
      if (i + 1 < $size(trace)) {b, a, v} <= trace[i + 1][3:0];
      g = trace[i][6]; c <= trace[i][5]; #0 d = trace[i][4];
      #5 {g, c, d} = 0;
    end
  end
endmodule
