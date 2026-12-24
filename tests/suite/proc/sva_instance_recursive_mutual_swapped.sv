/*
:name: sva_instance_recursive_mutual_swapped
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
:expected_stdout: @sva_instance_recursive_mutual_swapped.expected
*/
module top;
  bit c, d, a, b, x, y, off;
  bit [1:0] n;
  int t;
  property even(p, q); p and (1'b1 |=> odd(q, p)); endproperty
  property odd(p, q); q and (1'b1 |=> even(p, q)); endproperty
  assert property (@(posedge c) a |=> even(a || x, b || y)) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic bit [8:0] trace [72] = '{
      9'b010110001, 9'b000000010, 9'b001011000, 9'b000010000, 9'b000100011, 9'b000110100,
      9'b010100101, 9'b000100101, 9'b011110010, 9'b000010001, 9'b011111000, 9'b000111011,
      9'b010101001, 9'b000111110, 9'b011111001, 9'b000000001, 9'b011110001, 9'b000110000,
      9'b011110010, 9'b000100011, 9'b000011001, 9'b000001001, 9'b010000011, 9'b000111001,
      9'b010111011, 9'b000110101, 9'b011100110, 9'b000101110, 9'b001111000, 9'b000001011,
      9'b010110001, 9'b000110011, 9'b001010011, 9'b000100010, 9'b001010000, 9'b000011001,
      9'b010001011, 9'b000110010, 9'b001010010, 9'b000010011, 9'b011010010, 9'b000110000,
      9'b011110011, 9'b000111010, 9'b001101010, 9'b000011000, 9'b001101010, 9'b000110110,
      9'b011110101, 9'b000110000, 9'b010011001, 9'b000000011, 9'b001110010, 9'b000000110,
      9'b000110011, 9'b000010000, 9'b011110000, 9'b000110001, 9'b000100011, 9'b000101000,
      9'b000110001, 9'b000100001, 9'b001000000, 9'b000100001, 9'b010110010, 9'b000110010,
      9'b011000001, 9'b000100111, 9'b000010011, 9'b000110011, 9'b010101010, 9'b000010111};
    {a, b, x, y, n} = trace[0][5:0];
    foreach (trace[i]) begin
      #1 t = i; off = trace[i][8];
      if (i + 1 < $size(trace)) {a, b, x, y, n} <= trace[i + 1][5:0];
      d <= trace[i][6]; c = trace[i][7];
    end
  end
endmodule
