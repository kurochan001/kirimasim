/*
:name: sva_instance_argument_or
:description: the values that a sequence gives to its caller, against the Annex F oracle
:tags: proc assert
:type: simulation
:lrm: 1800-2023 16.8.2 16.10 F.5.5
:oracle: spec
:spec_check: ai
:fourstate: no
:nondeterministic: no
:generator: gen_sva_instance_matrix.py@1
:top_module: top
:expected_stdout: @sva_instance_argument_or.expected
*/
module top;
  bit c, d, a, b, x, y, off;
  bit [1:0] n;
  int t;
  sequence s(local output bit [1:0] w); (a, w = n) ##1 b; endsequence
  sequence u(local output bit [1:0] w); a ##2 (b, w = n + 1); endsequence
  property p; bit [1:0] k, m; @(posedge c) (s(k) or u(k)) |=> (n != k || y); endproperty
  assert property (p) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic bit [8:0] trace [72] = '{
      9'b010100001, 9'b000010001, 9'b010000001, 9'b000010001, 9'b010100101, 9'b000110110,
      9'b010110100, 9'b000010101, 9'b001110100, 9'b000011101, 9'b011111000, 9'b000111000,
      9'b000100010, 9'b000010000, 9'b011100001, 9'b000010010, 9'b010110001, 9'b000110010,
      9'b010100011, 9'b000010011, 9'b001111010, 9'b000110000, 9'b011000010, 9'b000110000,
      9'b001100000, 9'b000010100, 9'b010010111, 9'b000000000, 9'b001110010, 9'b000000001,
      9'b011010000, 9'b000100001, 9'b011110001, 9'b000010010, 9'b000100010, 9'b000111110,
      9'b010100000, 9'b000010000, 9'b001010001, 9'b000010011, 9'b011111001, 9'b000110011,
      9'b011100010, 9'b000110100, 9'b000110111, 9'b000110101, 9'b010010101, 9'b000100010,
      9'b010100001, 9'b000101111, 9'b011010110, 9'b000010110, 9'b010010010, 9'b000100010,
      9'b011111011, 9'b000110000, 9'b010100000, 9'b000110010, 9'b000000011, 9'b000010011,
      9'b010100000, 9'b000101010, 9'b011111011, 9'b000100011, 9'b010110010, 9'b000110011,
      9'b001110000, 9'b000110001, 9'b001000001, 9'b000110000, 9'b011110011, 9'b000110011};
    {a, b, x, y, n} = trace[0][5:0];
    foreach (trace[i]) begin
      #1 t = i; off = trace[i][8];
      if (i + 1 < $size(trace)) {a, b, x, y, n} <= trace[i + 1][5:0];
      d <= trace[i][6]; c = trace[i][7];
    end
  end
endmodule
