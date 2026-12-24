/*
:name: sva_abort_named_accept
:description: an abort of a named property, against the Annex F oracle
:tags: proc assert
:type: simulation
:lrm: 1800-2023 16.12.14 F.5.1 F.5.3.1
:oracle: spec
:spec_check: ai
:fourstate: no
:nondeterministic: no
:generator: gen_sva_abort_matrix.py@1
:top_module: top
:expected_stdout: @sva_abort_named_accept.expected
*/
module top;
  bit c, d, a, b, x, y, off;
  bit [1:0] n;
  int t;
  property p(q, s); accept_on (q) s; endproperty
  assert property (@(posedge c) a |=> p(x, b ##1 a)) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic bit [8:0] trace [72] = '{
      9'b000100011, 9'b000110000, 9'b001110001, 9'b000000010, 9'b010010001, 9'b000110000,
      9'b011010010, 9'b000000010, 9'b011000101, 9'b000010111, 9'b001010000, 9'b000100001,
      9'b000000011, 9'b000100010, 9'b010110000, 9'b000100001, 9'b000110000, 9'b000000000,
      9'b000010011, 9'b000100001, 9'b000000100, 9'b000000011, 9'b010100000, 9'b000110000,
      9'b010110000, 9'b000110011, 9'b011100001, 9'b000010001, 9'b011110010, 9'b000010010,
      9'b010110000, 9'b000110010, 9'b011110001, 9'b000010000, 9'b011000001, 9'b000110000,
      9'b000111011, 9'b000001000, 9'b010110010, 9'b000111010, 9'b001111001, 9'b000000001,
      9'b010110000, 9'b000100000, 9'b010111001, 9'b000010000, 9'b001010011, 9'b000010001,
      9'b010010010, 9'b000100000, 9'b011010000, 9'b000010000, 9'b011000100, 9'b000010011,
      9'b010110010, 9'b000000011, 9'b011100011, 9'b000110000, 9'b000000000, 9'b000010111,
      9'b010110110, 9'b000010010, 9'b011110011, 9'b000000010, 9'b000100001, 9'b000000001,
      9'b010100000, 9'b000010011, 9'b001110011, 9'b000110010, 9'b001010111, 9'b000110010};
    {a, b, x, y, n} = trace[0][5:0];
    foreach (trace[i]) begin
      #1 t = i; off = trace[i][8];
      if (i + 1 < $size(trace)) {a, b, x, y, n} <= trace[i + 1][5:0];
      d <= trace[i][6]; c = trace[i][7];
    end
  end
endmodule
