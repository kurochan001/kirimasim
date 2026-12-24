/*
:name: sva_multiclock_sampled_past_flow_mixed
:description: sampled value functions on the clocks that flow to them, against the Annex F oracle
:tags: proc assert
:type: simulation
:lrm: 1800-2023 16.10 16.13 16.16.1 F.5.1
:oracle: spec
:spec_check: ai
:fourstate: no
:nondeterministic: no
:generator: gen_sva_multiclock_matrix.py@1
:top_module: top
:expected_stdout: @sva_multiclock_sampled_past_flow_mixed.expected
*/
module top;
  bit c, d, e, a, b, x, y, r, any, gate;
  bit [1:0] n;
  int t;
  assert property (@(posedge c) a ##1 @(posedge d) b |=> $past(x)) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic bit [9:0] trace [48] = '{
      10'b0001001011, 10'b0101010110, 10'b0011010101, 10'b0011100110, 10'b0011011001, 10'b0010010010,
      10'b0010010000, 10'b0100111110, 10'b0101011001, 10'b0100011101, 10'b0110110101, 10'b0110001010,
      10'b0010100001, 10'b0111110111, 10'b0001001110, 10'b0010100111, 10'b0010000111, 10'b0101111000,
      10'b0110111100, 10'b0110010100, 10'b0001101111, 10'b0001100111, 10'b0011111100, 10'b0101001110,
      10'b0100010001, 10'b0110001010, 10'b0010111111, 10'b0100011001, 10'b0111111011, 10'b0111111010,
      10'b0100101110, 10'b0010001111, 10'b0011110111, 10'b0111100001, 10'b0100100011, 10'b0100111110,
      10'b0011001110, 10'b0001111011, 10'b0100111001, 10'b0100000111, 10'b0110111001, 10'b0100001110,
      10'b0001011001, 10'b0010101110, 10'b0101101101, 10'b0001111001, 10'b0001100100, 10'b0011111000};
    {a, b, x, y, n} = trace[0][5:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][9]; gate = trace[i][7];
      if (i + 1 < $size(trace)) {a, b, x, y, n} <= trace[i + 1][5:0];
      d <= gate; c = trace[i][8]; any = 1; #0 e = trace[i][6];
      #5 {c, d, e, any} = 0;
    end
  end
endmodule
