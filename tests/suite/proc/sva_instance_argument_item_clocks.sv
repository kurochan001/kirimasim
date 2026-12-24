/*
:name: sva_instance_argument_item_clocks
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
:expected_stdout: @sva_instance_argument_item_clocks.expected
*/
module top;
  bit c, d, a, b, x, y, off;
  bit [1:0] n;
  int t;
  property p; bit [1:0] k, m; @(posedge c) ((a ##1 @(posedge d) b), k = n) |=> (n != k || y); endproperty
  assert property (p) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic bit [8:0] trace [72] = '{
      9'b010110010, 9'b000100011, 9'b000001001, 9'b000001010, 9'b010010001, 9'b000110011,
      9'b000110011, 9'b000011001, 9'b000100001, 9'b000111001, 9'b001001001, 9'b000110010,
      9'b010111101, 9'b000111101, 9'b001001111, 9'b000011011, 9'b011100010, 9'b000100001,
      9'b011110010, 9'b000100010, 9'b010010011, 9'b000110001, 9'b001110010, 9'b000101010,
      9'b010101001, 9'b000001011, 9'b010111000, 9'b000111010, 9'b010111001, 9'b000101100,
      9'b010010111, 9'b000110010, 9'b011100001, 9'b000100011, 9'b010010011, 9'b000110000,
      9'b010110101, 9'b000110111, 9'b000111011, 9'b000101010, 9'b011101011, 9'b000011001,
      9'b010101010, 9'b000111100, 9'b010000100, 9'b000010100, 9'b010100111, 9'b000010001,
      9'b010110000, 9'b000010011, 9'b011100010, 9'b000011001, 9'b001101000, 9'b000010111,
      9'b010110010, 9'b000110011, 9'b010000010, 9'b000110011, 9'b000100011, 9'b000010001,
      9'b000110000, 9'b000000000, 9'b010110010, 9'b000110010, 9'b011110001, 9'b000110010,
      9'b010100011, 9'b000110011, 9'b011000001, 9'b000110011, 9'b010110011, 9'b000010001};
    {a, b, x, y, n} = trace[0][5:0];
    foreach (trace[i]) begin
      #1 t = i; off = trace[i][8];
      if (i + 1 < $size(trace)) {a, b, x, y, n} <= trace[i + 1][5:0];
      d <= trace[i][6]; c = trace[i][7];
    end
  end
endmodule
