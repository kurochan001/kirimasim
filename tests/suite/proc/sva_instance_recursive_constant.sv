/*
:name: sva_instance_recursive_constant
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
:expected_stdout: @sva_instance_recursive_constant.expected
*/
module top;
  bit c, d, a, b, x, y, off;
  bit [1:0] n;
  int t;
  property r(p); (p || a) and (1'b1 |=> r(b)); endproperty
  assert property (@(posedge c) a |=> r(x || y)) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic bit [8:0] trace [72] = '{
      9'b010110101, 9'b000101111, 9'b010101101, 9'b000000011, 9'b000000000, 9'b000100000,
      9'b011010011, 9'b000110001, 9'b011110000, 9'b000110010, 9'b001110010, 9'b000100010,
      9'b010110010, 9'b000000000, 9'b011110010, 9'b000100011, 9'b010010010, 9'b000111011,
      9'b011001000, 9'b000111011, 9'b011110110, 9'b000110000, 9'b010000001, 9'b000110011,
      9'b001111001, 9'b000010000, 9'b000101000, 9'b000111100, 9'b011111010, 9'b000110100,
      9'b001110000, 9'b000010001, 9'b011111000, 9'b000010001, 9'b011110101, 9'b000111011,
      9'b000010011, 9'b000110010, 9'b010110011, 9'b000100010, 9'b011111000, 9'b000011001,
      9'b011111111, 9'b000110111, 9'b000010100, 9'b000010110, 9'b010000000, 9'b000000011,
      9'b011010011, 9'b000100011, 9'b010100010, 9'b000110011, 9'b001110001, 9'b000010000,
      9'b000100011, 9'b000110111, 9'b010010101, 9'b000110001, 9'b010000000, 9'b000101000,
      9'b011110110, 9'b000100011, 9'b010110001, 9'b000000001, 9'b001010001, 9'b000010100,
      9'b010110000, 9'b000000010, 9'b000100110, 9'b000110100, 9'b000010010, 9'b000100010};
    {a, b, x, y, n} = trace[0][5:0];
    foreach (trace[i]) begin
      #1 t = i; off = trace[i][8];
      if (i + 1 < $size(trace)) {a, b, x, y, n} <= trace[i + 1][5:0];
      d <= trace[i][6]; c = trace[i][7];
    end
  end
endmodule
