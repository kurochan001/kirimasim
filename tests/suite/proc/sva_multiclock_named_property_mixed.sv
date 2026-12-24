/*
:name: sva_multiclock_named_property_mixed
:description: clocks through named sequences and properties, against the Annex F oracle
:tags: proc assert
:type: simulation
:lrm: 1800-2023 16.10 16.13 16.16.1 F.5.1
:oracle: spec
:spec_check: ai
:fourstate: no
:nondeterministic: no
:generator: gen_sva_multiclock_matrix.py@1
:top_module: top
:expected_stdout: @sva_multiclock_named_property_mixed.expected
*/
module top;
  bit c, d, e, a, b, x, y, r, any, gate;
  bit [1:0] n;
  int t;
  property q; @(posedge c) a |-> r1; endproperty
  property r1; b |=> @(posedge d) x; endproperty
  assert property (q) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic bit [9:0] trace [48] = '{
      10'b0110111110, 10'b0110111110, 10'b0011110101, 10'b0001011111, 10'b0110000111, 10'b0010100100,
      10'b0101100110, 10'b0001101111, 10'b0101011000, 10'b0010101100, 10'b0001010100, 10'b0111100111,
      10'b0011101000, 10'b0111000000, 10'b0001011100, 10'b0101101000, 10'b0101101111, 10'b0111110010,
      10'b0001011010, 10'b0100101110, 10'b0111011000, 10'b0110010001, 10'b0111100100, 10'b0110111000,
      10'b0111001100, 10'b0010111011, 10'b0110011001, 10'b0111011001, 10'b0010010101, 10'b0011111101,
      10'b0110101111, 10'b0010110001, 10'b0111111001, 10'b0010101101, 10'b0010000110, 10'b0001111011,
      10'b0100100110, 10'b0001110001, 10'b0001010111, 10'b0100110010, 10'b0101111011, 10'b0111001101,
      10'b0001110001, 10'b0100110101, 10'b0110101000, 10'b0011011110, 10'b0001111000, 10'b0010001000};
    {a, b, x, y, n} = trace[0][5:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][9]; gate = trace[i][7];
      if (i + 1 < $size(trace)) {a, b, x, y, n} <= trace[i + 1][5:0];
      d <= gate; c = trace[i][8]; any = 1; #0 e = trace[i][6];
      #5 {c, d, e, any} = 0;
    end
  end
endmodule
