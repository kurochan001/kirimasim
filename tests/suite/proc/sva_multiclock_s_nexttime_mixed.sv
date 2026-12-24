/*
:name: sva_multiclock_s_nexttime_mixed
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
:expected_stdout: @sva_multiclock_s_nexttime_mixed.expected
*/
module top;
  bit c, d, e, a, b, x, y, r, any, gate;
  bit [1:0] n;
  int t;
  assert property (@(posedge c) a |=> @(posedge d) s_nexttime [2] (@(posedge c) b)) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic bit [9:0] trace [48] = '{
      10'b0111001110, 10'b0001110000, 10'b0111011100, 10'b0010111000, 10'b0110001010, 10'b0110010000,
      10'b0001001110, 10'b0011010000, 10'b0001111111, 10'b0011100111, 10'b0001111110, 10'b0110110110,
      10'b0100111001, 10'b0011111110, 10'b0111011111, 10'b0010011010, 10'b0101000111, 10'b0100111111,
      10'b0110111001, 10'b0101001101, 10'b0111111101, 10'b0111010010, 10'b0111110101, 10'b0100100101,
      10'b0110010100, 10'b0100111101, 10'b0111111110, 10'b0100011100, 10'b0101110110, 10'b0001000100,
      10'b0100111111, 10'b0001101101, 10'b0100101010, 10'b0011111011, 10'b0111111100, 10'b0101111101,
      10'b0111000100, 10'b0001001111, 10'b0101111110, 10'b0100001101, 10'b0010101001, 10'b0001011100,
      10'b0111101100, 10'b0111111111, 10'b0100110000, 10'b0001100010, 10'b0011101001, 10'b0001101110};
    {a, b, x, y, n} = trace[0][5:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][9]; gate = trace[i][7];
      if (i + 1 < $size(trace)) {a, b, x, y, n} <= trace[i + 1][5:0];
      d <= gate; c = trace[i][8]; any = 1; #0 e = trace[i][6];
      #5 {c, d, e, any} = 0;
    end
  end
endmodule
