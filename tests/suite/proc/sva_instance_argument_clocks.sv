/*
:name: sva_instance_argument_clocks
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
:expected_stdout: @sva_instance_argument_clocks.expected
*/
module top;
  bit c, d, a, b, x, y, off;
  bit [1:0] n;
  int t;
  sequence s(local output bit [1:0] w); a ##1 @(posedge d) (b, w = n); endsequence
  property p; bit [1:0] k, m; @(posedge c) s(k) |=> (n != k || y); endproperty
  assert property (p) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic bit [8:0] trace [72] = '{
      9'b011000000, 9'b000110000, 9'b001101000, 9'b000000001, 9'b011110001, 9'b000111010,
      9'b010100010, 9'b000110011, 9'b011100100, 9'b000100000, 9'b011100010, 9'b000110010,
      9'b011100010, 9'b000010011, 9'b010110001, 9'b000110001, 9'b000001011, 9'b000110001,
      9'b011110010, 9'b000110000, 9'b010110010, 9'b000100011, 9'b000110001, 9'b000010000,
      9'b010111001, 9'b000001011, 9'b011110000, 9'b000010001, 9'b011110000, 9'b000110011,
      9'b011010001, 9'b000011011, 9'b000010001, 9'b000100001, 9'b010110011, 9'b000110011,
      9'b011110110, 9'b000000010, 9'b011000010, 9'b000010101, 9'b011110001, 9'b000110001,
      9'b010110011, 9'b000100011, 9'b000110010, 9'b000010000, 9'b011110011, 9'b000111001,
      9'b010011000, 9'b000111000, 9'b010010001, 9'b000111011, 9'b011110011, 9'b000011011,
      9'b010101001, 9'b000101001, 9'b011111011, 9'b000001001, 9'b001110011, 9'b000010000,
      9'b011000010, 9'b000100000, 9'b001111010, 9'b000110000, 9'b010100010, 9'b000000011,
      9'b011100010, 9'b000110001, 9'b011110010, 9'b000100001, 9'b000100010, 9'b000110001};
    {a, b, x, y, n} = trace[0][5:0];
    foreach (trace[i]) begin
      #1 t = i; off = trace[i][8];
      if (i + 1 < $size(trace)) {a, b, x, y, n} <= trace[i + 1][5:0];
      d <= trace[i][6]; c = trace[i][7];
    end
  end
endmodule
