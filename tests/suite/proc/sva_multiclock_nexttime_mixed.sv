/*
:name: sva_multiclock_nexttime_mixed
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
:expected_stdout: @sva_multiclock_nexttime_mixed.expected
*/
module top;
  bit c, d, e, a, b, x, y, r, any, gate;
  bit [1:0] n;
  int t;
  assert property (@(posedge c) nexttime @(posedge d) b) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic bit [9:0] trace [48] = '{
      10'b0010111001, 10'b0111011101, 10'b0110101011, 10'b0011110011, 10'b0100011110, 10'b0011111110,
      10'b0111010000, 10'b0001111011, 10'b0111011001, 10'b0011111110, 10'b0111110000, 10'b0001111011,
      10'b0110011001, 10'b0101111100, 10'b0010001111, 10'b0001100010, 10'b0100110011, 10'b0011110011,
      10'b0101001110, 10'b0111101101, 10'b0110011010, 10'b0010110101, 10'b0011111110, 10'b0001001101,
      10'b0001010100, 10'b0111101110, 10'b0011000101, 10'b0011000000, 10'b0100011100, 10'b0010001100,
      10'b0001010100, 10'b0111100011, 10'b0111111110, 10'b0010010010, 10'b0100111111, 10'b0100110011,
      10'b0111111100, 10'b0100111000, 10'b0101011100, 10'b0010000011, 10'b0010011001, 10'b0001111001,
      10'b0100111101, 10'b0001101011, 10'b0110100000, 10'b0110110111, 10'b0001011101, 10'b0011101110};
    {a, b, x, y, n} = trace[0][5:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][9]; gate = trace[i][7];
      if (i + 1 < $size(trace)) {a, b, x, y, n} <= trace[i + 1][5:0];
      d <= gate; c = trace[i][8]; any = 1; #0 e = trace[i][6];
      #5 {c, d, e, any} = 0;
    end
  end
endmodule
