/*
:name: sva_multiclock_local_end_mixed
:description: local variables on several clocks, against the Annex F oracle
:tags: proc assert
:type: simulation
:lrm: 1800-2023 16.10 16.13 16.16.1 F.5.1
:oracle: spec
:spec_check: ai
:fourstate: no
:nondeterministic: no
:generator: gen_sva_multiclock_matrix.py@1
:top_module: top
:expected_stdout: @sva_multiclock_local_end_mixed.expected
*/
module top;
  bit c, d, e, a, b, x, y, r, any, gate;
  bit [1:0] n;
  int t;
  property p; int v; @(posedge c) ((a ##1 @(posedge d) b), v = n) |=> (n >= v); endproperty
  assert property (p) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic bit [9:0] trace [48] = '{
      10'b0001110000, 10'b0010100011, 10'b0011111001, 10'b0101110100, 10'b0001010101, 10'b0001001000,
      10'b0001100001, 10'b0110101110, 10'b0111111110, 10'b0001001101, 10'b0010111011, 10'b0100000110,
      10'b0111001101, 10'b0110100100, 10'b0101111111, 10'b0110111000, 10'b0010111101, 10'b0100011110,
      10'b0110110101, 10'b0101111001, 10'b0010100101, 10'b0101010111, 10'b0111011011, 10'b0100000110,
      10'b0100011100, 10'b0100111001, 10'b0011100100, 10'b0110111000, 10'b0110000101, 10'b0010010101,
      10'b0100101001, 10'b0011011010, 10'b0100110111, 10'b0111111110, 10'b0011011111, 10'b0010101101,
      10'b0111100100, 10'b0100000000, 10'b0010111001, 10'b0010001101, 10'b0100110110, 10'b0011001101,
      10'b0010110000, 10'b0011101001, 10'b0111111111, 10'b0001000101, 10'b0010111111, 10'b0010110100};
    {a, b, x, y, n} = trace[0][5:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][9]; gate = trace[i][7];
      if (i + 1 < $size(trace)) {a, b, x, y, n} <= trace[i + 1][5:0];
      d <= gate; c = trace[i][8]; any = 1; #0 e = trace[i][6];
      #5 {c, d, e, any} = 0;
    end
  end
endmodule
