/*
:name: sva_multiclock_cover_sequence_longer_apart
:description: the matches of a sequence on several clocks, against the Annex F oracle
:tags: proc assert
:type: simulation
:lrm: 1800-2023 16.10 16.13 16.16.1 F.5.1
:oracle: spec
:spec_check: ai
:fourstate: no
:nondeterministic: no
:generator: gen_sva_multiclock_matrix.py@1
:top_module: top
:expected_stdout: @sva_multiclock_cover_sequence_longer_apart.expected
*/
module top;
  bit c, d, e, a, b, x, y, r, any, gate;
  bit [1:0] n;
  int t;
  cover sequence (@(posedge c) a ##[1:2] b ##1 @(posedge d) x[*2] ##1 y) $display("%0d match", t);
  initial begin
    automatic bit [9:0] trace [48] = '{
      10'b0010010100, 10'b0010011001, 10'b0001011100, 10'b0100110011, 10'b0100111101, 10'b0100101111,
      10'b0100111101, 10'b0100011001, 10'b0010001111, 10'b0010100111, 10'b0100010111, 10'b0100110010,
      10'b0100100100, 10'b0100111100, 10'b0100011110, 10'b0001101101, 10'b0010110111, 10'b0010010011,
      10'b0010011010, 10'b0100111110, 10'b0010011100, 10'b0100111010, 10'b0010010111, 10'b0100110101,
      10'b0100010111, 10'b0100011000, 10'b0100101110, 10'b0010111011, 10'b0100111100, 10'b0001010001,
      10'b0100111101, 10'b0010111111, 10'b0100111000, 10'b0100001001, 10'b0010011110, 10'b0010110101,
      10'b0100111010, 10'b0100110110, 10'b0010100010, 10'b0010111010, 10'b0100110001, 10'b0100110100,
      10'b0100110100, 10'b0100111100, 10'b0001001011, 10'b0001101011, 10'b0100111010, 10'b0001011010};
    {a, b, x, y, n} = trace[0][5:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][9]; gate = trace[i][7];
      if (i + 1 < $size(trace)) {a, b, x, y, n} <= trace[i + 1][5:0];
      d <= gate; c = trace[i][8]; any = 1; #0 e = trace[i][6];
      #5 {c, d, e, any} = 0;
    end
  end
endmodule
