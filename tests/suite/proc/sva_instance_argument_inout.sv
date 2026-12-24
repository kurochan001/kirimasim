/*
:name: sva_instance_argument_inout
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
:expected_stdout: @sva_instance_argument_inout.expected
*/
module top;
  bit c, d, a, b, x, y, off;
  bit [1:0] n;
  int t;
  sequence s(local inout bit [1:0] v); (a, v = v + 1) ##1 b; endsequence
  property p; bit [1:0] k, m; @(posedge c) (1'b1, k = n) ##0 s(k) |=> (n != k || y); endproperty
  assert property (p) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic bit [8:0] trace [72] = '{
      9'b001110010, 9'b000100001, 9'b011010101, 9'b000100100, 9'b001000001, 9'b000110010,
      9'b001000100, 9'b000010001, 9'b011111001, 9'b000111010, 9'b010010000, 9'b000011010,
      9'b010001000, 9'b000001001, 9'b010110010, 9'b000010010, 9'b011110000, 9'b000110010,
      9'b001100001, 9'b000110011, 9'b010011010, 9'b000101011, 9'b010111001, 9'b000110111,
      9'b011100000, 9'b000110011, 9'b011010010, 9'b000100011, 9'b010110011, 9'b000110000,
      9'b011110001, 9'b000110111, 9'b001110100, 9'b000010110, 9'b010101100, 9'b000010110,
      9'b010111010, 9'b000111010, 9'b010111001, 9'b000110000, 9'b000100011, 9'b000100000,
      9'b011100010, 9'b000111100, 9'b010101100, 9'b000100000, 9'b001010010, 9'b000110000,
      9'b010010100, 9'b000110000, 9'b010110011, 9'b000111010, 9'b010110011, 9'b000010001,
      9'b011100000, 9'b000101000, 9'b010111011, 9'b000110001, 9'b011000010, 9'b000100100,
      9'b010110111, 9'b000100000, 9'b000010000, 9'b000110010, 9'b010110010, 9'b000100010,
      9'b011110001, 9'b000010001, 9'b001001000, 9'b000111000, 9'b011111000, 9'b000110111};
    {a, b, x, y, n} = trace[0][5:0];
    foreach (trace[i]) begin
      #1 t = i; off = trace[i][8];
      if (i + 1 < $size(trace)) {a, b, x, y, n} <= trace[i + 1][5:0];
      d <= trace[i][6]; c = trace[i][7];
    end
  end
endmodule
