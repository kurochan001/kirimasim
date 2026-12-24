/*
:name: sva_instance_recursive_sequence_property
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
:expected_stdout: @sva_instance_recursive_sequence_property.expected
*/
module top;
  bit c, d, a, b, x, y, off;
  bit [1:0] n;
  int t;
  property r(sequence s, property q); s |=> q and r(s, q); endproperty
  assert property (@(posedge c) r(a ##1 b, y |-> a)) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic bit [8:0] trace [72] = '{
      9'b011110010, 9'b000010000, 9'b010100111, 9'b000010001, 9'b010110011, 9'b000100101,
      9'b011110001, 9'b000110000, 9'b011100001, 9'b000110010, 9'b011111001, 9'b000101001,
      9'b011000000, 9'b000100010, 9'b010110100, 9'b000110111, 9'b010110011, 9'b000000001,
      9'b010100010, 9'b000110011, 9'b010110001, 9'b000010001, 9'b011110011, 9'b000100111,
      9'b011110111, 9'b000100110, 9'b011110001, 9'b000110000, 9'b011101001, 9'b000010001,
      9'b000110000, 9'b000010011, 9'b001010001, 9'b000011000, 9'b010001011, 9'b000111001,
      9'b011010000, 9'b000110010, 9'b010000000, 9'b000100010, 9'b011110001, 9'b000000110,
      9'b011010000, 9'b000100010, 9'b010001000, 9'b000010011, 9'b011100000, 9'b000100101,
      9'b000100000, 9'b000010011, 9'b011110000, 9'b000110110, 9'b000010001, 9'b000110001,
      9'b010000010, 9'b000010001, 9'b010010010, 9'b000110001, 9'b011010111, 9'b000110110,
      9'b000110110, 9'b000000011, 9'b010110011, 9'b000100011, 9'b001100010, 9'b000100001,
      9'b011100000, 9'b000110000, 9'b011110010, 9'b000100001, 9'b001111111, 9'b000110101};
    {a, b, x, y, n} = trace[0][5:0];
    foreach (trace[i]) begin
      #1 t = i; off = trace[i][8];
      if (i + 1 < $size(trace)) {a, b, x, y, n} <= trace[i + 1][5:0];
      d <= trace[i][6]; c = trace[i][7];
    end
  end
endmodule
