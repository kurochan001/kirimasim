/*
:name: sva_abort_triggered_accept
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
:expected_stdout: @sva_abort_triggered_accept.expected
*/
module top;
  bit c, d, a, b, x, y, off;
  bit [1:0] n;
  int t;
  sequence s; @(posedge c) a ##1 b; endsequence
  assert property (@(posedge c) a |=> accept_on (x) (s.triggered ##1 b)) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic bit [8:0] trace [72] = '{
      9'b011101010, 9'b000110010, 9'b011111011, 9'b000010010, 9'b001110010, 9'b000110010,
      9'b001110100, 9'b000000000, 9'b001110010, 9'b000010010, 9'b000110010, 9'b000110110,
      9'b011110011, 9'b000000011, 9'b011100000, 9'b000110110, 9'b000101011, 9'b000111010,
      9'b010100011, 9'b000100010, 9'b010100010, 9'b000111011, 9'b011111000, 9'b000110111,
      9'b011100011, 9'b000110000, 9'b011100001, 9'b000011000, 9'b010110111, 9'b000110001,
      9'b010010011, 9'b000110000, 9'b011100100, 9'b000000001, 9'b001110011, 9'b000110011,
      9'b010010001, 9'b000010011, 9'b011110000, 9'b000101011, 9'b000111110, 9'b000110001,
      9'b011111000, 9'b000100011, 9'b011010011, 9'b000010111, 9'b011100101, 9'b000110101,
      9'b011010110, 9'b000100011, 9'b011000010, 9'b000001011, 9'b000010101, 9'b000110000,
      9'b011111011, 9'b000001111, 9'b010100010, 9'b000000000, 9'b001110001, 9'b000110010,
      9'b010110001, 9'b000111110, 9'b010100110, 9'b000101011, 9'b000110011, 9'b000110011,
      9'b010010000, 9'b000110000, 9'b001111001, 9'b000111010, 9'b011101111, 9'b000010011};
    {a, b, x, y, n} = trace[0][5:0];
    foreach (trace[i]) begin
      #1 t = i; off = trace[i][8];
      if (i + 1 < $size(trace)) {a, b, x, y, n} <= trace[i + 1][5:0];
      d <= trace[i][6]; c = trace[i][7];
    end
  end
endmodule
