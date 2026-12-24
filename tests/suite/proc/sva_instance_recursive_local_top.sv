/*
:name: sva_instance_recursive_local_top
:description: local variables of a recursive property, against the Annex F oracle
:tags: proc assert
:type: simulation
:lrm: 1800-2023 16.10 16.12.17 F.7
:oracle: spec
:spec_check: ai
:fourstate: no
:nondeterministic: no
:generator: gen_sva_instance_matrix.py@1
:top_module: top
:expected_stdout: @sva_instance_recursive_local_top.expected
*/
module top;
  bit c, d, a, b, x, y, off;
  bit [1:0] n;
  int t;
  property r(local input int k); @(posedge c) k > 0 |-> (a || b) and (1'b1 |=> r(k - 1)); endproperty
  assert property (r(n)) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic bit [8:0] trace [72] = '{
      9'b011010010, 9'b000110011, 9'b010100011, 9'b000011011, 9'b010011001, 9'b000011011,
      9'b001010011, 9'b000000010, 9'b001010001, 9'b000100010, 9'b011110001, 9'b000110000,
      9'b010110011, 9'b000100010, 9'b011110001, 9'b000100011, 9'b010110011, 9'b000111110,
      9'b010000010, 9'b000100010, 9'b001010010, 9'b000110000, 9'b010110000, 9'b000100010,
      9'b011110000, 9'b000110010, 9'b011111001, 9'b000110010, 9'b011010010, 9'b000000000,
      9'b011110000, 9'b000110001, 9'b011011010, 9'b000110101, 9'b000110011, 9'b000110010,
      9'b001111001, 9'b000010001, 9'b001100011, 9'b000110001, 9'b011000001, 9'b000000110,
      9'b011110010, 9'b000110010, 9'b000110101, 9'b000110111, 9'b011100000, 9'b000010001,
      9'b001110000, 9'b000000000, 9'b010110011, 9'b000110011, 9'b011010011, 9'b000111000,
      9'b010011010, 9'b000111010, 9'b011011001, 9'b000101000, 9'b011110111, 9'b000110001,
      9'b010101000, 9'b000100011, 9'b010110100, 9'b000110001, 9'b011110111, 9'b000100000,
      9'b011000010, 9'b000111011, 9'b001011011, 9'b000011011, 9'b010111010, 9'b000110001};
    {a, b, x, y, n} = trace[0][5:0];
    foreach (trace[i]) begin
      #1 t = i; off = trace[i][8];
      if (i + 1 < $size(trace)) {a, b, x, y, n} <= trace[i + 1][5:0];
      d <= trace[i][6]; c = trace[i][7];
    end
  end
endmodule
