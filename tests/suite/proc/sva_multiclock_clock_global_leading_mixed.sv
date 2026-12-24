/*
:name: sva_multiclock_clock_global_leading_mixed
:description: one form of the leading clock, against the Annex F oracle
:tags: proc assert
:type: simulation
:lrm: 1800-2023 16.10 16.13 16.16.1 F.5.1
:oracle: spec
:spec_check: ai
:fourstate: no
:nondeterministic: no
:generator: gen_sva_multiclock_matrix.py@1
:top_module: top
:expected_stdout: @sva_multiclock_clock_global_leading_mixed.expected
*/
module top;
  bit c, d, e, a, b, x, y, r, any, gate;
  bit [1:0] n;
  int t;
  global clocking @(posedge d); endclocking
  assert property (@($global_clock) a ##1 @(posedge c) b |=> @(posedge d) x) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic bit [9:0] trace [48] = '{
      10'b0100111110, 10'b0100101111, 10'b0111101100, 10'b0100011001, 10'b0011101011, 10'b0110110001,
      10'b0011111000, 10'b0111110011, 10'b0011111100, 10'b0110101011, 10'b0110110010, 10'b0111101101,
      10'b0011111100, 10'b0010011100, 10'b0101000111, 10'b0001100111, 10'b0110001101, 10'b0111100111,
      10'b0111110110, 10'b0101111010, 10'b0101101110, 10'b0011110000, 10'b0111000011, 10'b0100100010,
      10'b0001010101, 10'b0100010100, 10'b0100000011, 10'b0001111100, 10'b0001110100, 10'b0010000011,
      10'b0001110000, 10'b0110010100, 10'b0110001101, 10'b0111111100, 10'b0011001011, 10'b0111111001,
      10'b0100111011, 10'b0101001111, 10'b0011001010, 10'b0001010101, 10'b0100110011, 10'b0111110110,
      10'b0110100000, 10'b0101101011, 10'b0111110100, 10'b0111001011, 10'b0001110111, 10'b0001101011};
    {a, b, x, y, n} = trace[0][5:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][9]; gate = trace[i][7];
      if (i + 1 < $size(trace)) {a, b, x, y, n} <= trace[i + 1][5:0];
      d <= gate; c = trace[i][8]; any = 1; #0 e = trace[i][6];
      #5 {c, d, e, any} = 0;
    end
  end
endmodule
