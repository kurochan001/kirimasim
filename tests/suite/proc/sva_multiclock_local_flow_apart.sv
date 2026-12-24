/*
:name: sva_multiclock_local_flow_apart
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
:expected_stdout: @sva_multiclock_local_flow_apart.expected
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
      10'b0001101011, 10'b0100000111, 10'b0001000001, 10'b0100100100, 10'b0010111110, 10'b0100011000,
      10'b0001011101, 10'b0100111110, 10'b0100100100, 10'b0010001000, 10'b0001101101, 10'b0100101110,
      10'b0100100001, 10'b0100101001, 10'b0010101100, 10'b0001110100, 10'b0001110000, 10'b0100101101,
      10'b0010001100, 10'b0010111101, 10'b0001101110, 10'b0100111010, 10'b0010001101, 10'b0100000011,
      10'b0010000111, 10'b0001101001, 10'b0100111101, 10'b0100001000, 10'b0100001111, 10'b0010001000,
      10'b0010011011, 10'b0100111011, 10'b0010001110, 10'b0100111000, 10'b0001010110, 10'b0010111111,
      10'b0100100011, 10'b0001010001, 10'b0001101110, 10'b0100110001, 10'b0001000001, 10'b0100000111,
      10'b0100111101, 10'b0001001111, 10'b0100111111, 10'b0010101100, 10'b0100111011, 10'b0100011111};
    {a, b, x, y, n} = trace[0][5:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][9]; gate = trace[i][7];
      if (i + 1 < $size(trace)) {a, b, x, y, n} <= trace[i + 1][5:0];
      d <= gate; c = trace[i][8]; any = 1; #0 e = trace[i][6];
      #5 {c, d, e, any} = 0;
    end
  end
endmodule
