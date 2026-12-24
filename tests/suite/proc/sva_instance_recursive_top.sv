/*
:name: sva_instance_recursive_top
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
:expected_stdout: @sva_instance_recursive_top.expected
*/
module top;
  bit c, d, a, b, x, y, off;
  bit [1:0] n;
  int t;
  property r(p); p and (1'b1 |=> r(p)); endproperty
  assert property (@(posedge c) r(a || b)) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic bit [8:0] trace [72] = '{
      9'b010000001, 9'b000100010, 9'b001010010, 9'b000010000, 9'b011010001, 9'b000110100,
      9'b011110110, 9'b000010001, 9'b000010001, 9'b000110001, 9'b010000001, 9'b000111000,
      9'b011010001, 9'b000010010, 9'b011011101, 9'b000100100, 9'b011110010, 9'b000110001,
      9'b001110011, 9'b000100101, 9'b010100001, 9'b000001011, 9'b000101110, 9'b000111100,
      9'b010111001, 9'b000111011, 9'b011101000, 9'b000011010, 9'b000001011, 9'b000110100,
      9'b010100100, 9'b000010100, 9'b011110011, 9'b000100000, 9'b001100000, 9'b000110001,
      9'b010110010, 9'b000000001, 9'b010110001, 9'b000100001, 9'b000110111, 9'b000000001,
      9'b001110011, 9'b000010010, 9'b010110001, 9'b000110001, 9'b011000011, 9'b000110010,
      9'b010100001, 9'b000100001, 9'b011110010, 9'b000100000, 9'b010000011, 9'b000110011,
      9'b011110011, 9'b000000010, 9'b010011011, 9'b000111001, 9'b010110011, 9'b000001001,
      9'b001000000, 9'b000100101, 9'b011110001, 9'b000110011, 9'b011010100, 9'b000110001,
      9'b010110011, 9'b000110010, 9'b010110001, 9'b000000011, 9'b010110001, 9'b000100000};
    {a, b, x, y, n} = trace[0][5:0];
    foreach (trace[i]) begin
      #1 t = i; off = trace[i][8];
      if (i + 1 < $size(trace)) {a, b, x, y, n} <= trace[i + 1][5:0];
      d <= trace[i][6]; c = trace[i][7];
    end
  end
endmodule
