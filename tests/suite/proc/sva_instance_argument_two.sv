/*
:name: sva_instance_argument_two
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
:expected_stdout: @sva_instance_argument_two.expected
*/
module top;
  bit c, d, a, b, x, y, off;
  bit [1:0] n;
  int t;
  sequence s(local inout bit [1:0] v, local output bit [1:0] w); (a, v = v + 1) ##1 (b, w = v ^ n); endsequence
  property p; bit [1:0] k, m; @(posedge c) (1'b1, k = n) ##0 s(k, m) |=> (n != k || n >= m); endproperty
  assert property (p) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic bit [8:0] trace [72] = '{
      9'b011111101, 9'b000110001, 9'b000110001, 9'b000110001, 9'b011100001, 9'b000110010,
      9'b010110000, 9'b000100001, 9'b000111110, 9'b000110110, 9'b011010111, 9'b000100110,
      9'b001010010, 9'b000111011, 9'b011011010, 9'b000011011, 9'b010110001, 9'b000010010,
      9'b010010001, 9'b000010000, 9'b001110010, 9'b000000001, 9'b010100011, 9'b000110111,
      9'b011101000, 9'b000110000, 9'b011110001, 9'b000110001, 9'b010110100, 9'b000111101,
      9'b010110011, 9'b000110000, 9'b010110011, 9'b000010001, 9'b010110010, 9'b000110001,
      9'b000000011, 9'b000100011, 9'b010010111, 9'b000100110, 9'b010100100, 9'b000000010,
      9'b010110010, 9'b000110001, 9'b010110101, 9'b000110000, 9'b010111000, 9'b000011001,
      9'b010110000, 9'b000001100, 9'b001110101, 9'b000100011, 9'b011110010, 9'b000110110,
      9'b010111001, 9'b000111000, 9'b011100010, 9'b000110111, 9'b011110010, 9'b000000010,
      9'b011000000, 9'b000100000, 9'b010110000, 9'b000000001, 9'b011111011, 9'b000100010,
      9'b001110000, 9'b000010000, 9'b010011001, 9'b000111110, 9'b010110010, 9'b000110010};
    {a, b, x, y, n} = trace[0][5:0];
    foreach (trace[i]) begin
      #1 t = i; off = trace[i][8];
      if (i + 1 < $size(trace)) {a, b, x, y, n} <= trace[i + 1][5:0];
      d <= trace[i][6]; c = trace[i][7];
    end
  end
endmodule
