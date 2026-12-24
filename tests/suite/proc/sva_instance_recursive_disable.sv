/*
:name: sva_instance_recursive_disable
:description: a recursive property and a disable condition, against the Annex F oracle
:tags: proc assert
:type: simulation
:lrm: 1800-2023 16.12.17 F.7
:oracle: spec
:spec_check: ai
:fourstate: no
:nondeterministic: no
:generator: gen_sva_instance_matrix.py@1
:top_module: top
:expected_stdout: @sva_instance_recursive_disable.expected
*/
module top;
  bit c, d, a, b, x, y, off;
  bit [1:0] n;
  int t;
  property r(p, q); q or (p and (1'b1 |=> r(p, q))); endproperty
  assert property (@(posedge c) disable iff (off) a |=> r(a || b, x && y)) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic bit [8:0] trace [72] = '{
      9'b011110001, 9'b000010101, 9'b001000011, 9'b000110010, 9'b000100001, 9'b000110011,
      9'b011110010, 9'b000010001, 9'b000010001, 9'b000110000, 9'b011111000, 9'b000101010,
      9'b010100010, 9'b000100001, 9'b011010110, 9'b000110100, 9'b101100011, 9'b000010010,
      9'b011100000, 9'b000000000, 9'b001110011, 9'b000110011, 9'b010110100, 9'b000110100,
      9'b010011010, 9'b000111011, 9'b010101000, 9'b000010011, 9'b010111111, 9'b000111101,
      9'b010011010, 9'b000011100, 9'b011110011, 9'b000010010, 9'b010010110, 9'b000110001,
      9'b010110001, 9'b000010001, 9'b011010110, 9'b000100010, 9'b011100001, 9'b100110000,
      9'b001110010, 9'b000110011, 9'b000010011, 9'b000110001, 9'b010100001, 9'b000110010,
      9'b011110011, 9'b000010001, 9'b010101001, 9'b000111010, 9'b000011001, 9'b000110001,
      9'b000110000, 9'b100100000, 9'b011010001, 9'b000100001, 9'b000110010, 9'b100111001,
      9'b010101011, 9'b000111000, 9'b111001111, 9'b000100001, 9'b011010010, 9'b000010010,
      9'b010110011, 9'b000100011, 9'b001100011, 9'b000110010, 9'b010100011, 9'b000110010};
    {a, b, x, y, n} = trace[0][5:0];
    foreach (trace[i]) begin
      #1 t = i; off = trace[i][8];
      if (i + 1 < $size(trace)) {a, b, x, y, n} <= trace[i + 1][5:0];
      d <= trace[i][6]; c = trace[i][7];
    end
  end
endmodule
