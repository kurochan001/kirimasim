/*
:name: sva_future_cover_sequence_late
:description: the matches of a sequence with a function of the next global tick, against the Annex F oracle
:tags: proc assert
:type: simulation
:lrm: 1800-2023 14.14 16.9.4 F.5
:oracle: spec
:spec_check: ai
:fourstate: yes
:nondeterministic: no
:generator: gen_sva_future_matrix.py@1
:top_module: top
:expected_stdout: @sva_future_cover_sequence_late.expected
*/
module top;
  bit g, c, d, b, r;
  logic a;
  logic [1:0] v;
  int t;
  global clocking @(posedge g); endclocking
  cover sequence (@(posedge c) b ##[1:2] $changing_gclk(v) ##[0:1] $future_gclk(b)) $display("%0d match", t);
  initial begin
    automatic logic [7:0] trace [56] = '{
      8'b01001011, 8'b01101x01, 8'b0110011x, 8'b01011001, 8'b001110zx, 8'b0000100z, 8'b01101011,
      8'b00111101, 8'b01001001, 8'b0101010x, 8'b00100110, 8'b01010100, 8'b0011101z, 8'b00111110,
      8'b00100101, 8'b00001111, 8'b0100011z, 8'b00111011, 8'b00111101, 8'b00011000, 8'b00100000,
      8'b0111110z, 8'b00111001, 8'b01001101, 8'b01111101, 8'b011101x0, 8'b010010z1, 8'b00110000,
      8'b01111xx1, 8'b011001z1, 8'b000001z0, 8'b001010z0, 8'b00001001, 8'b01101011, 8'b00100110,
      8'b00100zz0, 8'b00101100, 8'b01101011, 8'b00010110, 8'b00101010, 8'b01111100, 8'b01001010,
      8'b0110100z, 8'b00101z01, 8'b01110111, 8'b0000010z, 8'b00011z01, 8'b00110x10, 8'b00101x11,
      8'b010111x0, 8'b00100111, 8'b01010110, 8'b000110z1, 8'b000010x1, 8'b00101z01, 8'b00100110};
    {b, a, v} = trace[0][3:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][7];
      if (i + 1 < $size(trace)) {b, a, v} <= trace[i + 1][3:0];
      g = trace[i][6]; c <= trace[i][5]; #0 d = trace[i][4];
      #5 {g, c, d} = 0;
    end
  end
endmodule
