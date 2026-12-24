/*
:name: sva_abort_nested_same_condition_reject
:description: an asynchronous abort in a property, against the Annex F oracle
:tags: proc assert
:type: simulation
:lrm: 1800-2023 16.12.14 F.5.1 F.5.3.1
:oracle: spec
:spec_check: ai
:fourstate: no
:nondeterministic: no
:generator: gen_sva_abort_matrix.py@1
:top_module: top
:expected_stdout: @sva_abort_nested_same_condition_reject.expected
*/
module top;
  bit c, d, a, b, x, y, off;
  bit [1:0] n;
  int t;
  assert property (@(posedge c) reject_on (x) accept_on (x) (a ##1 b ##1 a)) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic bit [8:0] trace [72] = '{
      9'b000000001, 9'b000010010, 9'b010010011, 9'b000110111, 9'b000110001, 9'b000110001,
      9'b010111010, 9'b000010101, 9'b011100111, 9'b000110110, 9'b010100011, 9'b000110000,
      9'b011100010, 9'b000010001, 9'b001000011, 9'b000100010, 9'b010010011, 9'b000010000,
      9'b011010001, 9'b000100100, 9'b011111000, 9'b000110001, 9'b011110010, 9'b000110010,
      9'b011110000, 9'b000111001, 9'b011010000, 9'b000101001, 9'b001110011, 9'b000100000,
      9'b001110110, 9'b000010011, 9'b010011001, 9'b000110011, 9'b011011001, 9'b000000001,
      9'b001100011, 9'b000100010, 9'b011110000, 9'b000110010, 9'b001010000, 9'b000100010,
      9'b010110000, 9'b000100011, 9'b011010001, 9'b000101011, 9'b010010010, 9'b000110010,
      9'b011010110, 9'b000000110, 9'b001000000, 9'b000000010, 9'b000000001, 9'b000000110,
      9'b011010000, 9'b000100101, 9'b011000100, 9'b000010010, 9'b001010010, 9'b000010100,
      9'b010000001, 9'b000110111, 9'b000011011, 9'b000110000, 9'b010110010, 9'b000000010,
      9'b010010001, 9'b000110001, 9'b000010111, 9'b000110000, 9'b011111000, 9'b000010101};
    {a, b, x, y, n} = trace[0][5:0];
    foreach (trace[i]) begin
      #1 t = i; off = trace[i][8];
      if (i + 1 < $size(trace)) {a, b, x, y, n} <= trace[i + 1][5:0];
      d <= trace[i][6]; c = trace[i][7];
    end
  end
endmodule
