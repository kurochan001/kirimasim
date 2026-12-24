/*
:name: sva_multiclock_local_argument_mixed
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
:expected_stdout: @sva_multiclock_local_argument_mixed.expected
*/
module top;
  bit c, d, e, a, b, x, y, r, any, gate;
  bit [1:0] n;
  int t;
  sequence s(local input int v); @(posedge d) b ##1 (n >= v); endsequence
  assert property (@(posedge c) a |=> s(n)) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic bit [9:0] trace [48] = '{
      10'b0111011110, 10'b0011100100, 10'b0011110110, 10'b0011101111, 10'b0001100110, 10'b0111111001,
      10'b0001101100, 10'b0101000100, 10'b0111101011, 10'b0101011101, 10'b0100000101, 10'b0110010011,
      10'b0110111001, 10'b0101110111, 10'b0010110111, 10'b0011110110, 10'b0011001101, 10'b0101000111,
      10'b0001100100, 10'b0011111010, 10'b0001100101, 10'b0011010100, 10'b0011100110, 10'b0001100110,
      10'b0101000011, 10'b0101011111, 10'b0101110110, 10'b0110111100, 10'b0100011110, 10'b0101001000,
      10'b0110101110, 10'b0111101100, 10'b0011010011, 10'b0100101111, 10'b0110010010, 10'b0100101001,
      10'b0110111110, 10'b0010110101, 10'b0010110110, 10'b0111000110, 10'b0001001000, 10'b0011100110,
      10'b0111000010, 10'b0010110100, 10'b0011011000, 10'b0010110111, 10'b0001111010, 10'b0110111011};
    {a, b, x, y, n} = trace[0][5:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][9]; gate = trace[i][7];
      if (i + 1 < $size(trace)) {a, b, x, y, n} <= trace[i + 1][5:0];
      d <= gate; c = trace[i][8]; any = 1; #0 e = trace[i][6];
      #5 {c, d, e, any} = 0;
    end
  end
endmodule
