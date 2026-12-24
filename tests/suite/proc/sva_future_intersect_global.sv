/*
:name: sva_future_intersect_global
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
:expected_stdout: @sva_future_intersect_global.expected
*/
module top;
  bit g, c, d, b, r;
  logic a;
  logic [1:0] v;
  int t;
  global clocking @(posedge g); endclocking
  assert property (@$global_clock ($changing_gclk(v) ##1 b) intersect (b ##1 $future_gclk(b))) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic logic [7:0] trace [56] = '{
      8'b0111110x, 8'b01101z10, 8'b0000111x, 8'b00011011, 8'b01101001, 8'b01111x01, 8'b01101x10,
      8'b0110101x, 8'b011101x0, 8'b01111x01, 8'b01110101, 8'b0110000x, 8'b01101001, 8'b00011010,
      8'b01111101, 8'b0110010x, 8'b01100011, 8'b011111zx, 8'b0110110x, 8'b00011111, 8'b01111011,
      8'b011110z0, 8'b01101x01, 8'b000011zx, 8'b01111010, 8'b00001x1z, 8'b01111110, 8'b0111100z,
      8'b01100101, 8'b01101001, 8'b01101011, 8'b00001101, 8'b01101010, 8'b00001010, 8'b00011x11,
      8'b000111x1, 8'b000000z1, 8'b00000101, 8'b01111111, 8'b01100x1z, 8'b00001101, 8'b0111100x,
      8'b01111111, 8'b011111z0, 8'b01101101, 8'b011111z0, 8'b01111x01, 8'b01110z01, 8'b01101100,
      8'b01111011, 8'b01111110, 8'b00010x00, 8'b00001010, 8'b01100z11, 8'b01111101, 8'b01110000};
    {b, a, v} = trace[0][3:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][7];
      if (i + 1 < $size(trace)) {b, a, v} <= trace[i + 1][3:0];
      g = trace[i][6]; c = trace[i][5]; #0 d = trace[i][4];
      #5 {g, c, d} = 0;
    end
  end
endmodule
