/*
:name: sva_multiclock_matched_multiclocked_apart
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
:expected_stdout: @sva_multiclock_matched_multiclocked_apart.expected
*/
module top;
  bit c, d, e, a, b, x, y, r, any, gate;
  bit [1:0] n;
  int t;
  sequence m; @(posedge c) a ##1 @(posedge d) b; endsequence
  assert property (@(posedge e) m.matched ##1 x) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic bit [9:0] trace [48] = '{
      10'b0001001101, 10'b0100010101, 10'b0010101101, 10'b0100001110, 10'b0010101111, 10'b0100110000,
      10'b0001011000, 10'b0100101011, 10'b0010001100, 10'b0100100001, 10'b0100100100, 10'b0100101011,
      10'b0010010010, 10'b0100111000, 10'b0100011111, 10'b0100111101, 10'b0001011101, 10'b0100011111,
      10'b0100101010, 10'b0001011000, 10'b0001110011, 10'b0100101111, 10'b0100101010, 10'b0010101101,
      10'b0010011000, 10'b0100010011, 10'b0100101101, 10'b0001101110, 10'b0001100010, 10'b0100111101,
      10'b0010110011, 10'b0010111001, 10'b0100111110, 10'b0100001110, 10'b0010101101, 10'b0010001110,
      10'b0100001010, 10'b0010111101, 10'b0010111101, 10'b0010011011, 10'b0010110110, 10'b0001110110,
      10'b0010010110, 10'b0010010010, 10'b0100110011, 10'b0010011111, 10'b0001001011, 10'b0100011011};
    {a, b, x, y, n} = trace[0][5:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][9]; gate = trace[i][7];
      if (i + 1 < $size(trace)) {a, b, x, y, n} <= trace[i + 1][5:0];
      d <= gate; c = trace[i][8]; any = 1; #0 e = trace[i][6];
      #5 {c, d, e, any} = 0;
    end
  end
endmodule
