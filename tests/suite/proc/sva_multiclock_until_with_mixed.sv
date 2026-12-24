/*
:name: sva_multiclock_until_with_mixed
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
:expected_stdout: @sva_multiclock_until_with_mixed.expected
*/
module top;
  bit c, d, e, a, b, x, y, r, any, gate;
  bit [1:0] n;
  int t;
  assert property (@(posedge c) (@(posedge d) (b || x)) until_with (a ##1 y)) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic bit [9:0] trace [48] = '{
      10'b0111010100, 10'b0011010000, 10'b0111001011, 10'b0101100010, 10'b0010011011, 10'b0110011010,
      10'b0010111001, 10'b0111001010, 10'b0001110010, 10'b0100111100, 10'b0100100101, 10'b0101111110,
      10'b0100010110, 10'b0010111010, 10'b0101110000, 10'b0100010011, 10'b0100010110, 10'b0111111110,
      10'b0010011001, 10'b0001110100, 10'b0111010100, 10'b0101000111, 10'b0001101101, 10'b0111101101,
      10'b0100100011, 10'b0100111110, 10'b0001101110, 10'b0100000001, 10'b0111000101, 10'b0100010101,
      10'b0100101010, 10'b0011111001, 10'b0101101110, 10'b0001111001, 10'b0010001010, 10'b0010000100,
      10'b0010110100, 10'b0111101001, 10'b0110110100, 10'b0110111110, 10'b0100111001, 10'b0001111110,
      10'b0010011101, 10'b0110111011, 10'b0011010101, 10'b0101001100, 10'b0111101110, 10'b0001101100};
    {a, b, x, y, n} = trace[0][5:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][9]; gate = trace[i][7];
      if (i + 1 < $size(trace)) {a, b, x, y, n} <= trace[i + 1][5:0];
      d <= gate; c = trace[i][8]; any = 1; #0 e = trace[i][6];
      #5 {c, d, e, any} = 0;
    end
  end
endmodule
