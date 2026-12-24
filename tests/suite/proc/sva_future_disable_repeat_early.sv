/*
:name: sva_future_disable_repeat_early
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
:expected_stdout: @sva_future_disable_repeat_early.expected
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
      8'b000000z1, 8'b00001111, 8'b001110zx, 8'b01101100, 8'b01111000, 8'b00001101, 8'b0111101x,
      8'b0011001x, 8'b01111000, 8'b00110111, 8'b0100000z, 8'b00101100, 8'b0111101z, 8'b01101x01,
      8'b1011100z, 8'b0011011x, 8'b0101010x, 8'b010010x0, 8'b01001111, 8'b01010101, 8'b01101100,
      8'b01000111, 8'b0111000z, 8'b010010x0, 8'b10101011, 8'b011110x0, 8'b01101111, 8'b11010101,
      8'b11001100, 8'b01110001, 8'b01110x10, 8'b00001z11, 8'b00111011, 8'b00001z11, 8'b111011z1,
      8'b011011x0, 8'b00111001, 8'b01111zx1, 8'b00101001, 8'b01000101, 8'b0001100z, 8'b11111x00,
      8'b00111010, 8'b011000x1, 8'b00011z01, 8'b011110z1, 8'b10100000, 8'b0000110z, 8'b0010001x,
      8'b00101001, 8'b010000x0, 8'b00110101, 8'b01010001, 8'b00011110, 8'b0010101z, 8'b00101111};
    {b, a, v} = trace[0][3:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][7];
      if (i + 1 < $size(trace)) {b, a, v} <= trace[i + 1][3:0];
      c = trace[i][5]; g <= trace[i][6]; #0 d = trace[i][4];
      #5 {g, c, d} = 0;
    end
  end
endmodule
