/*
:name: sva_multiclock_named_property_apart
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
:expected_stdout: @sva_multiclock_named_property_apart.expected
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
      10'b0010111111, 10'b0100001010, 10'b0010010110, 10'b0010111011, 10'b0010101111, 10'b0100110010,
      10'b0001100011, 10'b0010010100, 10'b0010000001, 10'b0010001001, 10'b0010101001, 10'b0010011010,
      10'b0010011101, 10'b0100001111, 10'b0100101000, 10'b0100010010, 10'b0010101101, 10'b0100010111,
      10'b0001011000, 10'b0010111101, 10'b0010011111, 10'b0100100110, 10'b0100111101, 10'b0100100001,
      10'b0010110110, 10'b0010011010, 10'b0100101010, 10'b0010111110, 10'b0001000011, 10'b0010101101,
      10'b0010011010, 10'b0100110110, 10'b0010101111, 10'b0010111101, 10'b0001110100, 10'b0100011111,
      10'b0010101110, 10'b0010111111, 10'b0001110011, 10'b0010011111, 10'b0100110000, 10'b0010001101,
      10'b0010110001, 10'b0100110011, 10'b0001011111, 10'b0100001100, 10'b0100111101, 10'b0001111010};
    {a, b, x, y, n} = trace[0][5:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][9]; gate = trace[i][7];
      if (i + 1 < $size(trace)) {a, b, x, y, n} <= trace[i + 1][5:0];
      d <= gate; c = trace[i][8]; any = 1; #0 e = trace[i][6];
      #5 {c, d, e, any} = 0;
    end
  end
endmodule
