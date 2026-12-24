/*
:name: sva_instance_recursive_no_arguments
:description: a recursive property, against the Annex F oracle
:tags: proc assert
:type: simulation
:lrm: 1800-2023 16.12.17 F.7
:oracle: spec
:spec_check: ai
:fourstate: no
:nondeterministic: no
:generator: gen_sva_instance_matrix.py@1
:top_module: top
:expected_stdout: @sva_instance_recursive_no_arguments.expected
*/
module top;
  bit c, d, a, b, x, y, off;
  bit [1:0] n;
  int t;
  property r; (a || b) and (1'b1 |=> r); endproperty
  assert property (@(posedge c) a |=> r) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic bit [8:0] trace [72] = '{
      9'b011010010, 9'b000110001, 9'b010110011, 9'b000000100, 9'b010100110, 9'b000110101,
      9'b000000100, 9'b000110110, 9'b001010011, 9'b000100000, 9'b010111011, 9'b000110010,
      9'b010100000, 9'b000101010, 9'b011111011, 9'b000010010, 9'b011100000, 9'b000010000,
      9'b000110010, 9'b000011011, 9'b000110000, 9'b000010011, 9'b011100001, 9'b000010000,
      9'b001000011, 9'b000110010, 9'b011010001, 9'b000100011, 9'b001100000, 9'b000000010,
      9'b011101000, 9'b000110000, 9'b010010101, 9'b000010000, 9'b011110011, 9'b000010011,
      9'b011110000, 9'b000100010, 9'b000110010, 9'b000101010, 9'b001111100, 9'b000110110,
      9'b000100100, 9'b000010101, 9'b011101011, 9'b000001010, 9'b011110000, 9'b000010011,
      9'b000111010, 9'b000011000, 9'b011001010, 9'b000110001, 9'b011100010, 9'b000110000,
      9'b001110001, 9'b000110100, 9'b010001110, 9'b000101001, 9'b011011101, 9'b000110111,
      9'b010110111, 9'b000110110, 9'b011000001, 9'b000100011, 9'b000000010, 9'b000110111,
      9'b011010101, 9'b000010000, 9'b000110000, 9'b000110001, 9'b001110000, 9'b000010010};
    {a, b, x, y, n} = trace[0][5:0];
    foreach (trace[i]) begin
      #1 t = i; off = trace[i][8];
      if (i + 1 < $size(trace)) {a, b, x, y, n} <= trace[i + 1][5:0];
      d <= trace[i][6]; c = trace[i][7];
    end
  end
endmodule
