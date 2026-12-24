/*
:name: sva_multiclock_cover_sequence_paren_apart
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
:expected_stdout: @sva_multiclock_cover_sequence_paren_apart.expected
*/
module top;
  bit c, d, e, a, b, x, y, r, any, gate;
  bit [1:0] n;
  int t;
  cover sequence (@(posedge c) (a ##1 @(posedge d) b) ##1 x) $display("%0d match", t);
  initial begin
    automatic bit [9:0] trace [48] = '{
      10'b0100001001, 10'b0100100011, 10'b0010100101, 10'b0001111110, 10'b0001111010, 10'b0100110011,
      10'b0100110111, 10'b0100011000, 10'b0001001011, 10'b0100010000, 10'b0100110110, 10'b0010101010,
      10'b0001001111, 10'b0100101101, 10'b0010100011, 10'b0001011111, 10'b0001101011, 10'b0100111111,
      10'b0100011110, 10'b0100101110, 10'b0100101011, 10'b0100111100, 10'b0010000110, 10'b0001100110,
      10'b0010100101, 10'b0001011100, 10'b0010111000, 10'b0100100001, 10'b0010111110, 10'b0100001101,
      10'b0010100100, 10'b0100110111, 10'b0010111001, 10'b0001110101, 10'b0010001001, 10'b0100110111,
      10'b0010011110, 10'b0100100100, 10'b0001011111, 10'b0010101011, 10'b0100110011, 10'b0001010010,
      10'b0010001010, 10'b0001011011, 10'b0010111111, 10'b0100110101, 10'b0010110101, 10'b0100111100};
    {a, b, x, y, n} = trace[0][5:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][9]; gate = trace[i][7];
      if (i + 1 < $size(trace)) {a, b, x, y, n} <= trace[i + 1][5:0];
      d <= gate; c = trace[i][8]; any = 1; #0 e = trace[i][6];
      #5 {c, d, e, any} = 0;
    end
  end
endmodule
