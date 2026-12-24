/*
:name: sva_future_disable_range_late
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
:expected_stdout: @sva_future_disable_range_late.expected
*/
module top;
  bit g, c, d, b, r;
  logic a;
  logic [1:0] v;
  int t;
  global clocking @(posedge g); endclocking
  assert property (@(posedge c) disable iff (r) b ##[1:2] $changing_gclk(v)) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic logic [7:0] trace [56] = '{
      8'b01011011, 8'b01111110, 8'b00101000, 8'b010010zx, 8'b01001100, 8'b01011001, 8'b01110110,
      8'b00100111, 8'b01111001, 8'b011001x1, 8'b01101100, 8'b11111000, 8'b001011x0, 8'b01101101,
      8'b00111001, 8'b0110000x, 8'b11100011, 8'b00000z11, 8'b11010010, 8'b00011111, 8'b001111zz,
      8'b0110101z, 8'b01111011, 8'b00101111, 8'b10101000, 8'b000111z1, 8'b00101100, 8'b0000000z,
      8'b01110100, 8'b01101zx1, 8'b0001100x, 8'b01111100, 8'b0111111z, 8'b0110111x, 8'b11010111,
      8'b01100000, 8'b01101001, 8'b01010001, 8'b0000100z, 8'b11000x10, 8'b011000zz, 8'b00000111,
      8'b01101001, 8'b00110100, 8'b00111110, 8'b01011100, 8'b000110zz, 8'b00000111, 8'b10010111,
      8'b00111011, 8'b00101100, 8'b00101111, 8'b01111101, 8'b00001z11, 8'b00101011, 8'b00111011};
    {b, a, v} = trace[0][3:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][7];
      if (i + 1 < $size(trace)) {b, a, v} <= trace[i + 1][3:0];
      g = trace[i][6]; c <= trace[i][5]; #0 d = trace[i][4];
      #5 {g, c, d} = 0;
    end
  end
endmodule
