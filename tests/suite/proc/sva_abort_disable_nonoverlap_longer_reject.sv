/*
:name: sva_abort_disable_nonoverlap_longer_reject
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
:expected_stdout: @sva_abort_disable_nonoverlap_longer_reject.expected
*/
module top;
  bit c, d, a, b, x, y, off;
  bit [1:0] n;
  int t;
  assert property (@(posedge c) disable iff (off) a ##1 b |=> reject_on (x) (b[*1:2] ##1 a)) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic bit [8:0] trace [72] = '{
      9'b010010010, 9'b000110010, 9'b001010000, 9'b000110001, 9'b011100110, 9'b000100111,
      9'b101000001, 9'b000100011, 9'b001100001, 9'b000110010, 9'b011110011, 9'b100001011,
      9'b001100100, 9'b000110001, 9'b011010011, 9'b100101010, 9'b010111100, 9'b000100100,
      9'b001100011, 9'b000010000, 9'b010110000, 9'b000110000, 9'b011100001, 9'b000110010,
      9'b011110010, 9'b000110000, 9'b011110001, 9'b000110011, 9'b001110011, 9'b000010011,
      9'b001001010, 9'b000110010, 9'b000110111, 9'b000100100, 9'b011011111, 9'b000001111,
      9'b010101100, 9'b000111111, 9'b000110011, 9'b000010011, 9'b011100010, 9'b000010110,
      9'b001000101, 9'b000101010, 9'b001111010, 9'b000110011, 9'b011000010, 9'b000110000,
      9'b010000110, 9'b000110111, 9'b000010011, 9'b100100101, 9'b000100000, 9'b000100000,
      9'b010110010, 9'b000000101, 9'b000110001, 9'b000001011, 9'b010110100, 9'b000100011,
      9'b001100111, 9'b000100010, 9'b011110011, 9'b000100001, 9'b011101010, 9'b100110010,
      9'b010110010, 9'b000101001, 9'b000101011, 9'b000000010, 9'b011000001, 9'b000100000};
    {a, b, x, y, n} = trace[0][5:0];
    foreach (trace[i]) begin
      #1 t = i; off = trace[i][8];
      if (i + 1 < $size(trace)) {a, b, x, y, n} <= trace[i + 1][5:0];
      d <= trace[i][6]; c = trace[i][7];
    end
  end
endmodule
