/*
:name: sva_instance_recursive_default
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
:expected_stdout: @sva_instance_recursive_default.expected
*/
module top;
  bit c, d, a, b, x, y, off;
  bit [1:0] n;
  int t;
  property r(p, bit q = 1'b0); (p || q) and (1'b1 |=> r(p)); endproperty
  assert property (@(posedge c) a |=> r(a || b, x)) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic bit [8:0] trace [72] = '{
      9'b011011010, 9'b000100011, 9'b010100010, 9'b000110010, 9'b011000010, 9'b000110110,
      9'b000100001, 9'b000000011, 9'b010000000, 9'b000000000, 9'b011110010, 9'b000110101,
      9'b010110000, 9'b000110011, 9'b011010011, 9'b000010010, 9'b010000010, 9'b000110100,
      9'b010010000, 9'b000000011, 9'b000010101, 9'b000110010, 9'b010010000, 9'b000100011,
      9'b001110101, 9'b000110001, 9'b000100011, 9'b000110001, 9'b011100010, 9'b000110011,
      9'b011010001, 9'b000110001, 9'b010100001, 9'b000000010, 9'b000010100, 9'b000010010,
      9'b001110000, 9'b000010011, 9'b010010011, 9'b000010111, 9'b000110101, 9'b000000000,
      9'b010110001, 9'b000110001, 9'b011110000, 9'b000001001, 9'b010010000, 9'b000110000,
      9'b011110010, 9'b000010001, 9'b011110010, 9'b000010100, 9'b001101001, 9'b000111001,
      9'b010010000, 9'b000000001, 9'b001110111, 9'b000010001, 9'b001110010, 9'b000101110,
      9'b011010000, 9'b000100000, 9'b011111010, 9'b000100010, 9'b001101000, 9'b000110000,
      9'b011001000, 9'b000110000, 9'b010100000, 9'b000110011, 9'b011110011, 9'b000000100};
    {a, b, x, y, n} = trace[0][5:0];
    foreach (trace[i]) begin
      #1 t = i; off = trace[i][8];
      if (i + 1 < $size(trace)) {a, b, x, y, n} <= trace[i + 1][5:0];
      d <= trace[i][6]; c = trace[i][7];
    end
  end
endmodule
