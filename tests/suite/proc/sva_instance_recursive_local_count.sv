/*
:name: sva_instance_recursive_local_count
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
:expected_stdout: @sva_instance_recursive_local_count.expected
*/
module top;
  bit c, d, a, b, x, y, off;
  bit [1:0] n;
  int t;
  property r(local input int k); k > 0 |-> (a || b) and (1'b1 |=> r(k - 1)); endproperty
  assert property (@(posedge c) a |=> r(n)) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic bit [8:0] trace [72] = '{
      9'b011110000, 9'b000110000, 9'b011111010, 9'b000111100, 9'b000110111, 9'b000000110,
      9'b000110010, 9'b000100011, 9'b010010000, 9'b000010001, 9'b010110010, 9'b000010101,
      9'b010100111, 9'b000101011, 9'b011110010, 9'b000110010, 9'b000010000, 9'b000010001,
      9'b011100000, 9'b000111011, 9'b010010100, 9'b000110000, 9'b001000011, 9'b000101011,
      9'b011101010, 9'b000010010, 9'b001010000, 9'b000110000, 9'b001110010, 9'b000001011,
      9'b010111010, 9'b000011000, 9'b001001001, 9'b000010010, 9'b011111011, 9'b000011001,
      9'b010111000, 9'b000000001, 9'b010110001, 9'b000110010, 9'b010010001, 9'b000011011,
      9'b010111000, 9'b000111000, 9'b010000001, 9'b000110010, 9'b000000100, 9'b000100011,
      9'b010110011, 9'b000010010, 9'b011110011, 9'b000110010, 9'b011110000, 9'b000010010,
      9'b001100010, 9'b000100011, 9'b010010101, 9'b000110010, 9'b010110010, 9'b000110011,
      9'b010000001, 9'b000110001, 9'b010010011, 9'b000010010, 9'b000110010, 9'b000110011,
      9'b001110001, 9'b000110001, 9'b011100011, 9'b000010010, 9'b011110101, 9'b000000100};
    {a, b, x, y, n} = trace[0][5:0];
    foreach (trace[i]) begin
      #1 t = i; off = trace[i][8];
      if (i + 1 < $size(trace)) {a, b, x, y, n} <= trace[i + 1][5:0];
      d <= trace[i][6]; c = trace[i][7];
    end
  end
endmodule
