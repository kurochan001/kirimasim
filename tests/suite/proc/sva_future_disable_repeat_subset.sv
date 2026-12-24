/*
:name: sva_future_disable_repeat_subset
:description: a disable condition between the ticks, against the Annex F oracle
:tags: proc assert
:type: simulation
:lrm: 1800-2023 14.14 16.9.4 F.5
:oracle: spec
:spec_check: ai
:fourstate: yes
:nondeterministic: no
:generator: gen_sva_future_matrix.py@1
:top_module: top
:expected_stdout: @sva_future_disable_repeat_subset.expected
*/
module top;
  bit g, c, d, b, r;
  logic a;
  logic [1:0] v;
  int t;
  global clocking @(posedge g); endclocking
  assert property (@(posedge c) disable iff (r) $changing_gclk(v)[*1:2] ##1 a) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic logic [7:0] trace [56] = '{
      8'b00000111, 8'b01100x01, 8'b00010100, 8'b01110110, 8'b01011zx0, 8'b01111111, 8'b01001101,
      8'b01110zz0, 8'b01100100, 8'b01001x00, 8'b01100000, 8'b011111z0, 8'b10000zz1, 8'b00001010,
      8'b01101z00, 8'b01101100, 8'b10011001, 8'b00011110, 8'b01101100, 8'b0100111x, 8'b011100z0,
      8'b11011011, 8'b00010111, 8'b01011100, 8'b00011zxz, 8'b00011111, 8'b00000000, 8'b0100100x,
      8'b00011110, 8'b111010z0, 8'b00000011, 8'b11111101, 8'b01111100, 8'b11011110, 8'b01100110,
      8'b01111101, 8'b0100111x, 8'b01011111, 8'b00011010, 8'b0110100z, 8'b00011001, 8'b0111100x,
      8'b01001000, 8'b11111100, 8'b01110011, 8'b01111010, 8'b01100x10, 8'b00001000, 8'b0111101x,
      8'b00001010, 8'b01101011, 8'b01000z11, 8'b00001001, 8'b00001110, 8'b00000110, 8'b00001100};
    {b, a, v} = trace[0][3:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][7];
      if (i + 1 < $size(trace)) {b, a, v} <= trace[i + 1][3:0];
      g = trace[i][6]; c = trace[i][5]; #0 d = trace[i][4];
      #5 {g, c, d} = 0;
    end
  end
endmodule
