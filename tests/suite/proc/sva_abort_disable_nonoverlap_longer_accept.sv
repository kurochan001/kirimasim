/*
:name: sva_abort_disable_nonoverlap_longer_accept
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
:expected_stdout: @sva_abort_disable_nonoverlap_longer_accept.expected
*/
module top;
  bit c, d, a, b, x, y, off;
  bit [1:0] n;
  int t;
  assert property (@(posedge c) disable iff (off) a ##1 b |=> accept_on (x) (b[*1:2] ##1 a)) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic bit [8:0] trace [72] = '{
      9'b011100011, 9'b000000011, 9'b011101010, 9'b000101011, 9'b001110011, 9'b000010011,
      9'b001110010, 9'b000100001, 9'b011110011, 9'b000110000, 9'b010010001, 9'b000101010,
      9'b011111000, 9'b100111000, 9'b110101010, 9'b000110010, 9'b101100000, 9'b100010101,
      9'b001111011, 9'b000011000, 9'b000110001, 9'b000100000, 9'b011110000, 9'b000000001,
      9'b001110010, 9'b000100001, 9'b110000111, 9'b000000001, 9'b011110111, 9'b000100011,
      9'b011110010, 9'b000101010, 9'b011011010, 9'b000000011, 9'b011100011, 9'b000011010,
      9'b011110000, 9'b000110000, 9'b010100000, 9'b000110010, 9'b001010011, 9'b000010010,
      9'b001101000, 9'b000101100, 9'b000110010, 9'b000010010, 9'b001110010, 9'b000100010,
      9'b000110110, 9'b000100010, 9'b011100010, 9'b000110010, 9'b001100001, 9'b000100010,
      9'b011110011, 9'b000110010, 9'b011110100, 9'b000110011, 9'b000010100, 9'b000100011,
      9'b000000010, 9'b000110111, 9'b010110100, 9'b000110000, 9'b011010000, 9'b000110010,
      9'b010100010, 9'b000100001, 9'b001110001, 9'b000010001, 9'b000011000, 9'b000000011};
    {a, b, x, y, n} = trace[0][5:0];
    foreach (trace[i]) begin
      #1 t = i; off = trace[i][8];
      if (i + 1 < $size(trace)) {a, b, x, y, n} <= trace[i + 1][5:0];
      d <= trace[i][6]; c = trace[i][7];
    end
  end
endmodule
