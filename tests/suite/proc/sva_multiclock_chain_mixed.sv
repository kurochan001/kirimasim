/*
:name: sva_multiclock_chain_mixed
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
:expected_stdout: @sva_multiclock_chain_mixed.expected
*/
module top;
  bit c, d, e, a, b, x, y, r, any, gate;
  bit [1:0] n;
  int t;
  assert property (@(posedge c) a ##1 @(posedge d) b ##1 @(posedge e) x) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic bit [9:0] trace [48] = '{
      10'b0011011101, 10'b0100011110, 10'b0100110000, 10'b0111111000, 10'b0111110101, 10'b0110101011,
      10'b0110011101, 10'b0001101101, 10'b0100001111, 10'b0001010111, 10'b0010010011, 10'b0010011001,
      10'b0100000010, 10'b0100110110, 10'b0001011010, 10'b0100100011, 10'b0111100110, 10'b0101011000,
      10'b0001011010, 10'b0001011110, 10'b0100001110, 10'b0110000101, 10'b0110000000, 10'b0110110000,
      10'b0100111000, 10'b0010110100, 10'b0001000011, 10'b0110110011, 10'b0101000000, 10'b0001001001,
      10'b0111011101, 10'b0001110110, 10'b0101000100, 10'b0101001010, 10'b0111111110, 10'b0011010100,
      10'b0011100011, 10'b0101110010, 10'b0111101001, 10'b0010001000, 10'b0111011010, 10'b0111110111,
      10'b0011100100, 10'b0111010010, 10'b0110111101, 10'b0110100111, 10'b0110111111, 10'b0111100111};
    {a, b, x, y, n} = trace[0][5:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][9]; gate = trace[i][7];
      if (i + 1 < $size(trace)) {a, b, x, y, n} <= trace[i + 1][5:0];
      d <= gate; c = trace[i][8]; any = 1; #0 e = trace[i][6];
      #5 {c, d, e, any} = 0;
    end
  end
endmodule
