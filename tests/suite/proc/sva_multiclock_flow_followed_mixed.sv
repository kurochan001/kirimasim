/*
:name: sva_multiclock_flow_followed_mixed
:description: a property on several clocks, against the Annex F oracle
:tags: proc assert
:type: simulation
:lrm: 1800-2023 16.10 16.13 16.16.1 F.5.1
:oracle: spec
:spec_check: ai
:fourstate: no
:nondeterministic: no
:generator: gen_sva_multiclock_matrix.py@1
:top_module: top
:expected_stdout: @sva_multiclock_flow_followed_mixed.expected
*/
module top;
  bit c, d, e, a, b, x, y, r, any, gate;
  bit [1:0] n;
  int t;
  assert property (@(posedge c) a ##0 @(posedge d) b #=# x) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic bit [9:0] trace [48] = '{
      10'b0111010111, 10'b0100100100, 10'b0011000101, 10'b0111010111, 10'b0001011111, 10'b0001101101,
      10'b0011000110, 10'b0001110100, 10'b0100110001, 10'b0011100001, 10'b0100011100, 10'b0111111001,
      10'b0011010101, 10'b0111000100, 10'b0010101110, 10'b0001001110, 10'b0111111100, 10'b0101000100,
      10'b0001010001, 10'b0101111001, 10'b0110100011, 10'b0001110011, 10'b0011011111, 10'b0001101011,
      10'b0110100101, 10'b0100000101, 10'b0001010110, 10'b0111111100, 10'b0110011001, 10'b0111000000,
      10'b0100111100, 10'b0111101000, 10'b0111010000, 10'b0101010111, 10'b0001101010, 10'b0011010110,
      10'b0101010100, 10'b0111110100, 10'b0101011001, 10'b0110010101, 10'b0001101100, 10'b0100111100,
      10'b0110110110, 10'b0011111110, 10'b0010100010, 10'b0101100111, 10'b0110010110, 10'b0100100111};
    {a, b, x, y, n} = trace[0][5:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][9]; gate = trace[i][7];
      if (i + 1 < $size(trace)) {a, b, x, y, n} <= trace[i + 1][5:0];
      d <= gate; c = trace[i][8]; any = 1; #0 e = trace[i][6];
      #5 {c, d, e, any} = 0;
    end
  end
endmodule
