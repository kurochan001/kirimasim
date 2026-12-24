/*
:name: sva_abort_cover_reject
:description: an abort in a property that is covered, against the Annex F oracle
:tags: proc assert
:type: simulation
:lrm: 1800-2023 16.12.14 16.14.3
:oracle: spec
:spec_check: ai
:fourstate: no
:nondeterministic: no
:generator: gen_sva_abort_matrix.py@1
:top_module: top
:expected_stdout: @sva_abort_cover_reject.expected
*/
module top;
  bit c, d, a, b, x, y, off;
  bit [1:0] n;
  int t;
  cover property (@(posedge c) a ##1 b |=> reject_on (x) (b[*1:2] ##1 a)) $display("%0d pass", t);
  initial begin
    automatic bit [8:0] trace [72] = '{
      9'b011000011, 9'b000110010, 9'b001110010, 9'b000110011, 9'b010110000, 9'b000011001,
      9'b011111011, 9'b000010010, 9'b011110000, 9'b000110000, 9'b000111011, 9'b000111001,
      9'b010100000, 9'b000111001, 9'b011110100, 9'b000111000, 9'b001111000, 9'b000001011,
      9'b011101001, 9'b000100011, 9'b011110000, 9'b000100010, 9'b000010100, 9'b000010001,
      9'b011110001, 9'b000111011, 9'b001101001, 9'b000100001, 9'b011110110, 9'b000110110,
      9'b000110010, 9'b000000010, 9'b010100010, 9'b000010000, 9'b000110001, 9'b000000011,
      9'b011011000, 9'b000111100, 9'b011110011, 9'b000100010, 9'b001111010, 9'b000111010,
      9'b011110101, 9'b000000001, 9'b010110000, 9'b000100010, 9'b010110000, 9'b000100010,
      9'b001100001, 9'b000001011, 9'b011111000, 9'b000101011, 9'b011100001, 9'b000100011,
      9'b010111000, 9'b000010000, 9'b010000001, 9'b000001110, 9'b010010101, 9'b000110001,
      9'b011100111, 9'b000100111, 9'b010111011, 9'b000111011, 9'b000010001, 9'b000010010,
      9'b010110101, 9'b000110001, 9'b010110110, 9'b000011111, 9'b010110111, 9'b000110011};
    {a, b, x, y, n} = trace[0][5:0];
    foreach (trace[i]) begin
      #1 t = i; off = trace[i][8];
      if (i + 1 < $size(trace)) {a, b, x, y, n} <= trace[i + 1][5:0];
      d <= trace[i][6]; c = trace[i][7];
    end
  end
endmodule
