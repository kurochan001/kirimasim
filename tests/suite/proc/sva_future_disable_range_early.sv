/*
:name: sva_future_disable_range_early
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
:expected_stdout: @sva_future_disable_range_early.expected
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
      8'b00100010, 8'b00000x11, 8'b0100110z, 8'b00000111, 8'b1010001x, 8'b0010011z, 8'b10100100,
      8'b01011101, 8'b10101000, 8'b01111x10, 8'b00111001, 8'b00000001, 8'b11010zz0, 8'b0100100z,
      8'b0110111z, 8'b0010100z, 8'b011111x1, 8'b01011001, 8'b000101z0, 8'b111010z0, 8'b000101z1,
      8'b010111z0, 8'b00011110, 8'b01111110, 8'b001111xx, 8'b11000001, 8'b01011z00, 8'b01111z11,
      8'b01110111, 8'b0010101z, 8'b000000x0, 8'b011011z1, 8'b01000101, 8'b00011010, 8'b00100110,
      8'b01001z11, 8'b0101111z, 8'b01001z11, 8'b01101100, 8'b01111110, 8'b01101010, 8'b11011110,
      8'b01001000, 8'b00110001, 8'b01001010, 8'b01101111, 8'b01111100, 8'b01101101, 8'b01010100,
      8'b01100000, 8'b01101001, 8'b0000000x, 8'b00010100, 8'b00011010, 8'b00101011, 8'b00111001};
    {b, a, v} = trace[0][3:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][7];
      if (i + 1 < $size(trace)) {b, a, v} <= trace[i + 1][3:0];
      c = trace[i][5]; g <= trace[i][6]; #0 d = trace[i][4];
      #5 {g, c, d} = 0;
    end
  end
endmodule
