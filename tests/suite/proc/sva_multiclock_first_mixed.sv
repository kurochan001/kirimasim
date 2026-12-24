/*
:name: sva_multiclock_first_mixed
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
:expected_stdout: @sva_multiclock_first_mixed.expected
*/
module top;
  bit c, d, e, a, b, x, y, r, any, gate;
  bit [1:0] n;
  int t;
  assert property (@(posedge c) first_match(a ##[1:2] b) ##1 @(posedge d) x) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic bit [9:0] trace [48] = '{
      10'b0101011101, 10'b0100101101, 10'b0011111011, 10'b0101100111, 10'b0001101000, 10'b0110101110,
      10'b0101101001, 10'b0110111001, 10'b0101111101, 10'b0111111011, 10'b0111011101, 10'b0010111101,
      10'b0011011101, 10'b0101011001, 10'b0100010111, 10'b0111001100, 10'b0101111011, 10'b0011101101,
      10'b0100001000, 10'b0001010101, 10'b0100101000, 10'b0101011000, 10'b0101110100, 10'b0011100000,
      10'b0101101111, 10'b0011111011, 10'b0111011100, 10'b0100011110, 10'b0111110101, 10'b0100001100,
      10'b0110101111, 10'b0010011001, 10'b0111100111, 10'b0010001111, 10'b0110111110, 10'b0010111001,
      10'b0110100011, 10'b0001001010, 10'b0111011100, 10'b0101010010, 10'b0100000010, 10'b0001001111,
      10'b0101001000, 10'b0011001101, 10'b0110110001, 10'b0110010101, 10'b0100111111, 10'b0001100000};
    {a, b, x, y, n} = trace[0][5:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][9]; gate = trace[i][7];
      if (i + 1 < $size(trace)) {a, b, x, y, n} <= trace[i + 1][5:0];
      d <= gate; c = trace[i][8]; any = 1; #0 e = trace[i][6];
      #5 {c, d, e, any} = 0;
    end
  end
endmodule
