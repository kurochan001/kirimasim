/*
:name: sva_multiclock_named_arguments_mixed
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
:expected_stdout: @sva_multiclock_named_arguments_mixed.expected
*/
module top;
  bit c, d, e, a, b, x, y, r, any, gate;
  bit [1:0] n;
  int t;
  property p(event k, event j, sequence s); @(k) a |=> @(j) s; endproperty
  assert property (p(posedge c, posedge d, b ##1 x)) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic bit [9:0] trace [48] = '{
      10'b0011111001, 10'b0001001111, 10'b0101001110, 10'b0110100100, 10'b0101111110, 10'b0011001101,
      10'b0111110001, 10'b0011111000, 10'b0001001000, 10'b0100111111, 10'b0110011001, 10'b0110000111,
      10'b0111101100, 10'b0101100110, 10'b0100111110, 10'b0111111010, 10'b0101011000, 10'b0111101110,
      10'b0110100001, 10'b0011001100, 10'b0101111101, 10'b0011111000, 10'b0001101100, 10'b0001100110,
      10'b0010001000, 10'b0100111011, 10'b0010010111, 10'b0110010100, 10'b0110010110, 10'b0100110010,
      10'b0110101010, 10'b0001011100, 10'b0101111001, 10'b0111100000, 10'b0010000101, 10'b0100101110,
      10'b0011011010, 10'b0001111101, 10'b0100011001, 10'b0100101000, 10'b0101001101, 10'b0111111110,
      10'b0100111101, 10'b0001001011, 10'b0010010001, 10'b0001111111, 10'b0100110100, 10'b0111101101};
    {a, b, x, y, n} = trace[0][5:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][9]; gate = trace[i][7];
      if (i + 1 < $size(trace)) {a, b, x, y, n} <= trace[i + 1][5:0];
      d <= gate; c = trace[i][8]; any = 1; #0 e = trace[i][6];
      #5 {c, d, e, any} = 0;
    end
  end
endmodule
