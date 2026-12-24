/*
:name: sva_multiclock_matched_implication_mixed
:description: a sequence method between clocks, against the Annex F oracle
:tags: proc assert
:type: simulation
:lrm: 1800-2023 16.10 16.13 16.16.1 F.5.1
:oracle: spec
:spec_check: ai
:fourstate: no
:nondeterministic: no
:generator: gen_sva_multiclock_matrix.py@1
:top_module: top
:expected_stdout: @sva_multiclock_matched_implication_mixed.expected
*/
module top;
  bit c, d, e, a, b, x, y, r, any, gate;
  bit [1:0] n;
  int t;
  sequence sc; @(posedge c) a ##1 b; endsequence
  assert property (@(posedge d) x |-> sc.matched) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic bit [9:0] trace [48] = '{
      10'b0001111000, 10'b0010010001, 10'b0001011101, 10'b0010101010, 10'b0011010100, 10'b0111011110,
      10'b0100100100, 10'b0001111000, 10'b0011111100, 10'b0101110111, 10'b0100001011, 10'b0011110101,
      10'b0100100011, 10'b0111110010, 10'b0100111110, 10'b0010100101, 10'b0001001110, 10'b0100111110,
      10'b0011110001, 10'b0001011010, 10'b0011010110, 10'b0111100110, 10'b0101111000, 10'b0110011100,
      10'b0101111010, 10'b0001110111, 10'b0001111110, 10'b0011011111, 10'b0001101111, 10'b0100111100,
      10'b0110011100, 10'b0011111101, 10'b0001100000, 10'b0100111111, 10'b0111101111, 10'b0111100111,
      10'b0100111101, 10'b0001011100, 10'b0111000101, 10'b0011110001, 10'b0101001100, 10'b0110011110,
      10'b0101010011, 10'b0111001100, 10'b0101101100, 10'b0100001111, 10'b0001000100, 10'b0111110111};
    {a, b, x, y, n} = trace[0][5:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][9]; gate = trace[i][7];
      if (i + 1 < $size(trace)) {a, b, x, y, n} <= trace[i + 1][5:0];
      d <= gate; c = trace[i][8]; any = 1; #0 e = trace[i][6];
      #5 {c, d, e, any} = 0;
    end
  end
endmodule
