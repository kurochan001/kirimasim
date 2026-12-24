/*
:name: sva_future_disable_repeat_late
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
:expected_stdout: @sva_future_disable_repeat_late.expected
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
      8'b00000100, 8'b01010111, 8'b00001z01, 8'b01010110, 8'b000110x1, 8'b0010100x, 8'b01001001,
      8'b00101xx1, 8'b00111z01, 8'b01111x01, 8'b01010xz0, 8'b00101z10, 8'b010110x1, 8'b1100100z,
      8'b00100111, 8'b00110100, 8'b01101011, 8'b01001x10, 8'b00001z00, 8'b01011101, 8'b0101010z,
      8'b01110011, 8'b00101100, 8'b01001z11, 8'b0010100z, 8'b00010101, 8'b11111111, 8'b01111x0z,
      8'b01100000, 8'b00001001, 8'b01001010, 8'b01011001, 8'b001111z0, 8'b01011000, 8'b11001110,
      8'b00101x00, 8'b01101101, 8'b001111z0, 8'b1001100x, 8'b00001x1x, 8'b0110101x, 8'b00101011,
      8'b01100100, 8'b00101z11, 8'b00111010, 8'b00101xz0, 8'b00010011, 8'b00101z11, 8'b011111x0,
      8'b11101zz1, 8'b10011010, 8'b11101101, 8'b01101000, 8'b00001101, 8'b00101000, 8'b001000z1};
    {b, a, v} = trace[0][3:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][7];
      if (i + 1 < $size(trace)) {b, a, v} <= trace[i + 1][3:0];
      g = trace[i][6]; c <= trace[i][5]; #0 d = trace[i][4];
      #5 {g, c, d} = 0;
    end
  end
endmodule
