/*
:name: sva_multiclock_local_flow_mixed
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
:expected_stdout: @sva_multiclock_local_flow_mixed.expected
*/
module top;
  bit c, d, e, a, b, x, y, r, any, gate;
  bit [1:0] n;
  int t;
  property p; int v; @(posedge c) (a, v = n) ##1 @(posedge d) b |=> @(posedge e) (n >= v); endproperty
  assert property (p) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic bit [9:0] trace [48] = '{
      10'b0111101001, 10'b0101100101, 10'b0110110101, 10'b0010111110, 10'b0101111111, 10'b0111010011,
      10'b0001001111, 10'b0001111111, 10'b0001011101, 10'b0101101101, 10'b0100111011, 10'b0110111110,
      10'b0100101100, 10'b0110011100, 10'b0110010000, 10'b0001110111, 10'b0110001000, 10'b0110011101,
      10'b0001001111, 10'b0001010111, 10'b0001100011, 10'b0001111101, 10'b0111010000, 10'b0010111100,
      10'b0111000100, 10'b0001101110, 10'b0010010111, 10'b0001000101, 10'b0101001000, 10'b0001110011,
      10'b0001000011, 10'b0110111111, 10'b0010111110, 10'b0001011100, 10'b0001000110, 10'b0001110010,
      10'b0010011101, 10'b0101110111, 10'b0111111011, 10'b0110110111, 10'b0010000110, 10'b0011111001,
      10'b0110010111, 10'b0001111111, 10'b0100100110, 10'b0101001110, 10'b0010001110, 10'b0110000100};
    {a, b, x, y, n} = trace[0][5:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][9]; gate = trace[i][7];
      if (i + 1 < $size(trace)) {a, b, x, y, n} <= trace[i + 1][5:0];
      d <= gate; c = trace[i][8]; any = 1; #0 e = trace[i][6];
      #5 {c, d, e, any} = 0;
    end
  end
endmodule
