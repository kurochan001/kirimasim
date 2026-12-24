/*
:name: sva_instance_recursive_weak_until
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
:expected_stdout: @sva_instance_recursive_weak_until.expected
*/
module top;
  bit c, d, a, b, x, y, off;
  bit [1:0] n;
  int t;
  property r(p, q); q or (p and (1'b1 |=> r(p, q))); endproperty
  assert property (@(posedge c) a |=> r(a || b, x && y)) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic bit [8:0] trace [72] = '{
      9'b001101010, 9'b000100001, 9'b011000000, 9'b000110010, 9'b000110001, 9'b000100010,
      9'b011010111, 9'b000000100, 9'b000100001, 9'b000100010, 9'b010000010, 9'b000110000,
      9'b010000101, 9'b000111000, 9'b010110010, 9'b000010010, 9'b001110001, 9'b000010011,
      9'b010000011, 9'b000110010, 9'b000110011, 9'b000110110, 9'b010110010, 9'b000001010,
      9'b010111011, 9'b000010010, 9'b011100011, 9'b000010011, 9'b010111000, 9'b000010111,
      9'b011110111, 9'b000101100, 9'b001101001, 9'b000110111, 9'b010110001, 9'b000110100,
      9'b000110010, 9'b000000001, 9'b011100001, 9'b000010001, 9'b010100001, 9'b000010000,
      9'b010110001, 9'b000110111, 9'b000100011, 9'b000100001, 9'b010110010, 9'b000000010,
      9'b011000000, 9'b000100011, 9'b010100000, 9'b000011010, 9'b010111001, 9'b000011000,
      9'b010101011, 9'b000000101, 9'b010100100, 9'b000100110, 9'b011010000, 9'b000010001,
      9'b011110001, 9'b000110011, 9'b010110001, 9'b000010100, 9'b010000100, 9'b000010011,
      9'b011110000, 9'b000110010, 9'b000100100, 9'b000100101, 9'b011110001, 9'b000110001};
    {a, b, x, y, n} = trace[0][5:0];
    foreach (trace[i]) begin
      #1 t = i; off = trace[i][8];
      if (i + 1 < $size(trace)) {a, b, x, y, n} <= trace[i + 1][5:0];
      d <= trace[i][6]; c = trace[i][7];
    end
  end
endmodule
