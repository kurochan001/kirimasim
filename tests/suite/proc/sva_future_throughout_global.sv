/*
:name: sva_future_throughout_global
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
:expected_stdout: @sva_future_throughout_global.expected
*/
module top;
  bit g, c, d, b, r;
  logic a;
  logic [1:0] v;
  int t;
  global clocking @(posedge g); endclocking
  assert property (@$global_clock b |-> $changing_gclk(v) throughout (b ##[1:2] b)) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic logic [7:0] trace [56] = '{
      8'b01111z0z, 8'b00001110, 8'b01111101, 8'b00011100, 8'b01101x01, 8'b01101111, 8'b00011010,
      8'b00010x11, 8'b01111111, 8'b000111z0, 8'b011100zx, 8'b01111011, 8'b01100zz1, 8'b00001111,
      8'b0110111x, 8'b0110111z, 8'b01101001, 8'b00000010, 8'b01101011, 8'b01111001, 8'b01101000,
      8'b01111101, 8'b0000111x, 8'b01110x11, 8'b01100110, 8'b01100110, 8'b01111x1x, 8'b01100001,
      8'b01111xz0, 8'b01100011, 8'b000110z1, 8'b00000z00, 8'b011110z1, 8'b01110000, 8'b01111x01,
      8'b01100010, 8'b00010z00, 8'b01100001, 8'b01101z1z, 8'b0110111x, 8'b011111x1, 8'b01101100,
      8'b00011010, 8'b01111101, 8'b01111110, 8'b01101110, 8'b01110000, 8'b01110100, 8'b01101110,
      8'b000011zx, 8'b00010000, 8'b0001100z, 8'b01111x10, 8'b01111x1z, 8'b01101000, 8'b011111zx};
    {b, a, v} = trace[0][3:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][7];
      if (i + 1 < $size(trace)) {b, a, v} <= trace[i + 1][3:0];
      g = trace[i][6]; c = trace[i][5]; #0 d = trace[i][4];
      #5 {g, c, d} = 0;
    end
  end
endmodule
