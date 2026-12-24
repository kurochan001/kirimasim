/*
:name: sva_multiclock_matched_implication_apart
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
:expected_stdout: @sva_multiclock_matched_implication_apart.expected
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
      10'b0001001001, 10'b0100001111, 10'b0010011111, 10'b0100111100, 10'b0100011000, 10'b0100001101,
      10'b0010011000, 10'b0010100011, 10'b0010101111, 10'b0100101101, 10'b0100111101, 10'b0010001010,
      10'b0001011100, 10'b0100111111, 10'b0010101111, 10'b0010111001, 10'b0100111111, 10'b0010000001,
      10'b0010011100, 10'b0010110100, 10'b0010010010, 10'b0100011011, 10'b0001001100, 10'b0010101000,
      10'b0100111010, 10'b0001111010, 10'b0100111001, 10'b0001100101, 10'b0010100100, 10'b0010000101,
      10'b0100010100, 10'b0100000011, 10'b0010001011, 10'b0100111110, 10'b0100100101, 10'b0010001100,
      10'b0010110110, 10'b0010010000, 10'b0100111011, 10'b0010101000, 10'b0010101010, 10'b0010101011,
      10'b0001011001, 10'b0010011111, 10'b0010110000, 10'b0100010111, 10'b0001111000, 10'b0010110001};
    {a, b, x, y, n} = trace[0][5:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][9]; gate = trace[i][7];
      if (i + 1 < $size(trace)) {a, b, x, y, n} <= trace[i + 1][5:0];
      d <= gate; c = trace[i][8]; any = 1; #0 e = trace[i][6];
      #5 {c, d, e, any} = 0;
    end
  end
endmodule
