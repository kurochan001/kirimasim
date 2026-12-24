/*
:name: sva_instance_recursive_local_clocks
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
:expected_stdout: @sva_instance_recursive_local_clocks.expected
*/
module top;
  bit c, d, a, b, x, y, off;
  bit [1:0] n;
  int t;
  property r(local input bit [1:0] v); @(posedge c) a |=> @(posedge d) ((n >= v || b) and (1'b1 |=> @(posedge c) r2(v + 1))); endproperty
  property r2(local input bit [1:0] v); @(posedge c) (n >= v || b) and (1'b1 |=> r2(v + 1)); endproperty
  assert property (r(n)) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic bit [8:0] trace [72] = '{
      9'b000110000, 9'b000101100, 9'b011100101, 9'b000000011, 9'b011110110, 9'b000110100,
      9'b010110000, 9'b000110010, 9'b011100001, 9'b000110111, 9'b001011011, 9'b000010011,
      9'b000001011, 9'b000101000, 9'b010011001, 9'b000010000, 9'b011110000, 9'b000110000,
      9'b011010001, 9'b000000000, 9'b011100001, 9'b000100011, 9'b001010010, 9'b000001110,
      9'b010101001, 9'b000010010, 9'b000100011, 9'b000010101, 9'b011110000, 9'b000000101,
      9'b011000111, 9'b000001000, 9'b011110000, 9'b000011010, 9'b010010010, 9'b000010001,
      9'b011010010, 9'b000110000, 9'b011100001, 9'b000110100, 9'b010110010, 9'b000010001,
      9'b010100000, 9'b000000000, 9'b010110110, 9'b000110001, 9'b000101010, 9'b000010010,
      9'b011000111, 9'b000110010, 9'b010000001, 9'b000110100, 9'b000000000, 9'b000100010,
      9'b011010010, 9'b000110000, 9'b000110001, 9'b000110011, 9'b011011001, 9'b000111000,
      9'b010001011, 9'b000100110, 9'b010000111, 9'b000010010, 9'b001100011, 9'b000100010,
      9'b011110010, 9'b000110011, 9'b001100001, 9'b000000000, 9'b011010000, 9'b000010011};
    {a, b, x, y, n} = trace[0][5:0];
    foreach (trace[i]) begin
      #1 t = i; off = trace[i][8];
      if (i + 1 < $size(trace)) {a, b, x, y, n} <= trace[i + 1][5:0];
      d <= trace[i][6]; c = trace[i][7];
    end
  end
endmodule
