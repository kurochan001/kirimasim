/*
:name: sva_instance_recursive_local_item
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
:expected_stdout: @sva_instance_recursive_local_item.expected
*/
module top;
  bit c, d, a, b, x, y, off;
  bit [1:0] n;
  int t;
  property r(p); bit [1:0] v; (p, v = n) |=> (n >= v || y) and r(p); endproperty
  assert property (@(posedge c) r(a)) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic bit [8:0] trace [72] = '{
      9'b010110010, 9'b000010000, 9'b001111011, 9'b000101001, 9'b010110011, 9'b000101100,
      9'b011111001, 9'b000110011, 9'b001110010, 9'b000110000, 9'b010110001, 9'b000100000,
      9'b011110001, 9'b000110001, 9'b001110100, 9'b000110101, 9'b000110110, 9'b000110000,
      9'b000110000, 9'b000110001, 9'b001010011, 9'b000100000, 9'b011110011, 9'b000100111,
      9'b010000111, 9'b000000010, 9'b010000010, 9'b000101000, 9'b010011000, 9'b000111011,
      9'b011110100, 9'b000000111, 9'b011100111, 9'b000110000, 9'b010110000, 9'b000010001,
      9'b000100000, 9'b000101010, 9'b001011100, 9'b000101101, 9'b000010011, 9'b000010011,
      9'b010100011, 9'b000100011, 9'b000010011, 9'b000110011, 9'b001000001, 9'b000110011,
      9'b011100001, 9'b000111010, 9'b011000010, 9'b000000010, 9'b010100011, 9'b000111001,
      9'b000011110, 9'b000000011, 9'b010110010, 9'b000110001, 9'b001100011, 9'b000010001,
      9'b011100011, 9'b000010000, 9'b001011011, 9'b000111001, 9'b011110000, 9'b000011001,
      9'b001110011, 9'b000110011, 9'b010010101, 9'b000111100, 9'b010010011, 9'b000001011};
    {a, b, x, y, n} = trace[0][5:0];
    foreach (trace[i]) begin
      #1 t = i; off = trace[i][8];
      if (i + 1 < $size(trace)) {a, b, x, y, n} <= trace[i + 1][5:0];
      d <= trace[i][6]; c = trace[i][7];
    end
  end
endmodule
