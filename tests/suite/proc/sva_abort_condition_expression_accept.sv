/*
:name: sva_abort_condition_expression_accept
:description: one form of the condition of an abort, against the Annex F oracle
:tags: proc assert
:type: simulation
:lrm: 1800-2023 16.12.14 F.5.1 F.5.3.1
:oracle: spec
:spec_check: ai
:fourstate: no
:nondeterministic: no
:generator: gen_sva_abort_matrix.py@1
:top_module: top
:expected_stdout: @sva_abort_condition_expression_accept.expected
*/
module top;
  bit c, d, a, b, x, y, off;
  bit [1:0] n;
  int t;
  assert property (@(posedge c) a |=> accept_on (x && !y) (b ##1 a)) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic bit [8:0] trace [72] = '{
      9'b000100011, 9'b000110000, 9'b010000011, 9'b000100010, 9'b001111110, 9'b000001000,
      9'b010111011, 9'b000111001, 9'b011010000, 9'b000010000, 9'b000100000, 9'b000100001,
      9'b011110101, 9'b000110100, 9'b001110100, 9'b000110110, 9'b011010000, 9'b000110000,
      9'b010110010, 9'b000111000, 9'b010110011, 9'b000110000, 9'b011101001, 9'b000110000,
      9'b010010001, 9'b000010001, 9'b011110000, 9'b000010011, 9'b011010011, 9'b000110011,
      9'b010011010, 9'b000111000, 9'b011011011, 9'b000110010, 9'b011010011, 9'b000111010,
      9'b011110011, 9'b000100000, 9'b011010110, 9'b000100011, 9'b011110000, 9'b000011010,
      9'b010000010, 9'b000010000, 9'b010110000, 9'b000000000, 9'b011110010, 9'b000110111,
      9'b011100011, 9'b000110011, 9'b010010000, 9'b000110011, 9'b010111001, 9'b000111000,
      9'b001101010, 9'b000010011, 9'b000010000, 9'b000110011, 9'b010110011, 9'b000100001,
      9'b010100011, 9'b000010010, 9'b011010001, 9'b000000011, 9'b001110011, 9'b000000010,
      9'b011110011, 9'b000100011, 9'b010100110, 9'b000100100, 9'b001000100, 9'b000111110};
    {a, b, x, y, n} = trace[0][5:0];
    foreach (trace[i]) begin
      #1 t = i; off = trace[i][8];
      if (i + 1 < $size(trace)) {a, b, x, y, n} <= trace[i + 1][5:0];
      d <= trace[i][6]; c = trace[i][7];
    end
  end
endmodule
