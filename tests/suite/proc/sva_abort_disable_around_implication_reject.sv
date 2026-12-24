/*
:name: sva_abort_disable_around_implication_reject
:description: an abort beside a disable condition, against the Annex F oracle
:tags: proc assert
:type: simulation
:lrm: 1800-2023 16.12 16.12.14 F.5.1
:oracle: spec
:spec_check: ai
:fourstate: no
:nondeterministic: no
:generator: gen_sva_abort_matrix.py@1
:top_module: top
:expected_stdout: @sva_abort_disable_around_implication_reject.expected
*/
module top;
  bit c, d, a, b, x, y, off;
  bit [1:0] n;
  int t;
  assert property (@(posedge c) disable iff (off) reject_on (x) (a |=> b ##1 a)) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic bit [8:0] trace [72] = '{
      9'b010010010, 9'b000100000, 9'b001010111, 9'b000010001, 9'b011100111, 9'b000101011,
      9'b010100000, 9'b000010001, 9'b001110000, 9'b000110010, 9'b000100001, 9'b000000010,
      9'b011110001, 9'b000011001, 9'b101011100, 9'b000001000, 9'b010011010, 9'b000100001,
      9'b010000010, 9'b000000000, 9'b010000110, 9'b000111101, 9'b010100000, 9'b000110011,
      9'b010100100, 9'b000100101, 9'b111110010, 9'b000110011, 9'b001110110, 9'b000010011,
      9'b010100110, 9'b000010001, 9'b011110001, 9'b000010001, 9'b001100010, 9'b000100001,
      9'b011110000, 9'b000101001, 9'b010110010, 9'b000110100, 9'b010110111, 9'b000110011,
      9'b011110001, 9'b000010100, 9'b001100010, 9'b100110011, 9'b010100011, 9'b000010111,
      9'b001110001, 9'b000110001, 9'b010100100, 9'b000110011, 9'b011110000, 9'b000110000,
      9'b011100110, 9'b000101010, 9'b011111100, 9'b000111010, 9'b111101001, 9'b000110011,
      9'b011000000, 9'b100110011, 9'b000010101, 9'b000100001, 9'b010110010, 9'b000000001,
      9'b010110001, 9'b000110000, 9'b000110011, 9'b000010011, 9'b010110001, 9'b000100011};
    {a, b, x, y, n} = trace[0][5:0];
    foreach (trace[i]) begin
      #1 t = i; off = trace[i][8];
      if (i + 1 < $size(trace)) {a, b, x, y, n} <= trace[i + 1][5:0];
      d <= trace[i][6]; c = trace[i][7];
    end
  end
endmodule
