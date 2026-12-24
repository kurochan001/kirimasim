/*
:name: sva_instance_argument_nested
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
:expected_stdout: @sva_instance_argument_nested.expected
*/
module top;
  bit c, d, a, b, x, y, off;
  bit [1:0] n;
  int t;
  sequence outer(local output bit [1:0] w); s(w) ##1 a; endsequence
  sequence s(local output bit [1:0] w); (b, w = n) ##1 (a || b); endsequence
  property p; bit [1:0] k, m; @(posedge c) outer(k) |=> (n != k || y); endproperty
  assert property (p) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic bit [8:0] trace [72] = '{
      9'b011010011, 9'b000100011, 9'b011110101, 9'b000110101, 9'b011100010, 9'b000100010,
      9'b011011010, 9'b000111010, 9'b001100000, 9'b000011011, 9'b010110001, 9'b000110011,
      9'b010111000, 9'b000111000, 9'b011010010, 9'b000011011, 9'b011110011, 9'b000111001,
      9'b010110011, 9'b000010010, 9'b001010010, 9'b000011010, 9'b011110010, 9'b000110000,
      9'b010001011, 9'b000111101, 9'b010011001, 9'b000110001, 9'b010010011, 9'b000110011,
      9'b010110010, 9'b000101010, 9'b011010000, 9'b000100011, 9'b011100001, 9'b000100011,
      9'b010100101, 9'b000100110, 9'b011100100, 9'b000010111, 9'b010100001, 9'b000110000,
      9'b011000000, 9'b000000001, 9'b000010001, 9'b000110001, 9'b010100011, 9'b000010001,
      9'b010100011, 9'b000000001, 9'b011101001, 9'b000010011, 9'b000010010, 9'b000100011,
      9'b010010001, 9'b000010000, 9'b010110010, 9'b000110000, 9'b000110011, 9'b000100010,
      9'b001111001, 9'b000100000, 9'b011110000, 9'b000000000, 9'b010111011, 9'b000111011,
      9'b011010011, 9'b000111000, 9'b000011011, 9'b000111000, 9'b010110100, 9'b000110100};
    {a, b, x, y, n} = trace[0][5:0];
    foreach (trace[i]) begin
      #1 t = i; off = trace[i][8];
      if (i + 1 < $size(trace)) {a, b, x, y, n} <= trace[i + 1][5:0];
      d <= trace[i][6]; c = trace[i][7];
    end
  end
endmodule
