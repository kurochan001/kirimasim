/*
:name: sva_multiclock_s_eventually_mixed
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
:expected_stdout: @sva_multiclock_s_eventually_mixed.expected
*/
module top;
  bit c, d, e, a, b, x, y, r, any, gate;
  bit [1:0] n;
  int t;
  assert property (@(posedge c) s_eventually (@(posedge d) b ##1 x)) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic bit [9:0] trace [48] = '{
      10'b0111101000, 10'b0101100100, 10'b0001111110, 10'b0111011111, 10'b0100101101, 10'b0001111101,
      10'b0100000101, 10'b0111001110, 10'b0100111011, 10'b0111011001, 10'b0001000010, 10'b0010000110,
      10'b0001001000, 10'b0011011001, 10'b0111000111, 10'b0011111100, 10'b0111011110, 10'b0010111100,
      10'b0110000111, 10'b0110010110, 10'b0100111101, 10'b0010001010, 10'b0001101010, 10'b0001001110,
      10'b0001011010, 10'b0110101011, 10'b0100001000, 10'b0101000111, 10'b0101101001, 10'b0010111100,
      10'b0101101101, 10'b0110000011, 10'b0111111000, 10'b0010111110, 10'b0001010110, 10'b0011001001,
      10'b0101101111, 10'b0010101111, 10'b0110100000, 10'b0011111000, 10'b0010111101, 10'b0110101101,
      10'b0101101111, 10'b0001111101, 10'b0101110110, 10'b0001111011, 10'b0111010110, 10'b0111101000};
    {a, b, x, y, n} = trace[0][5:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][9]; gate = trace[i][7];
      if (i + 1 < $size(trace)) {a, b, x, y, n} <= trace[i + 1][5:0];
      d <= gate; c = trace[i][8]; any = 1; #0 e = trace[i][6];
      #5 {c, d, e, any} = 0;
    end
  end
endmodule
