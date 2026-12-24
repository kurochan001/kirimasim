/*
:name: sva_abort_local_accept
:description: an abort around a use of a local variable, against the Annex F oracle
:tags: proc assert
:type: simulation
:lrm: 1800-2023 16.10 16.12.14 F.5.1
:oracle: spec
:spec_check: ai
:fourstate: no
:nondeterministic: no
:generator: gen_sva_abort_matrix.py@1
:top_module: top
:expected_stdout: @sva_abort_local_accept.expected
*/
module top;
  bit c, d, a, b, x, y, off;
  bit [1:0] n;
  int t;
  property p; bit [1:0] v; @(posedge c) (a, v = n) |=> accept_on (x) (n != v) ##1 (n >= v); endproperty
  assert property (p) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic bit [8:0] trace [72] = '{
      9'b000010111, 9'b000110001, 9'b010000010, 9'b000010011, 9'b011110011, 9'b000100100,
      9'b011110110, 9'b000101001, 9'b010010011, 9'b000010011, 9'b010110000, 9'b000110001,
      9'b000010001, 9'b000100001, 9'b011001001, 9'b000000100, 9'b000110001, 9'b000010011,
      9'b010110010, 9'b000101001, 9'b010101001, 9'b000000001, 9'b011100101, 9'b000010110,
      9'b011010110, 9'b000110001, 9'b001011001, 9'b000111011, 9'b010000000, 9'b000100010,
      9'b011100001, 9'b000110001, 9'b010100010, 9'b000100011, 9'b011100110, 9'b000000000,
      9'b011000000, 9'b000000001, 9'b011110100, 9'b000111100, 9'b001110010, 9'b000100000,
      9'b010100010, 9'b000010000, 9'b011010000, 9'b000110010, 9'b010010011, 9'b000110010,
      9'b010110001, 9'b000010101, 9'b010110100, 9'b000110111, 9'b010110100, 9'b000110010,
      9'b010000110, 9'b000111001, 9'b011101101, 9'b000110001, 9'b000110011, 9'b000011100,
      9'b011101001, 9'b000100010, 9'b010110010, 9'b000000001, 9'b011001011, 9'b000111011,
      9'b010000010, 9'b000101011, 9'b011110001, 9'b000110110, 9'b010010010, 9'b000010001};
    {a, b, x, y, n} = trace[0][5:0];
    foreach (trace[i]) begin
      #1 t = i; off = trace[i][8];
      if (i + 1 < $size(trace)) {a, b, x, y, n} <= trace[i + 1][5:0];
      d <= trace[i][6]; c = trace[i][7];
    end
  end
endmodule
