/*
:name: sva_multiclock_sampled_past_flow_apart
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
:expected_stdout: @sva_multiclock_sampled_past_flow_apart.expected
*/
module top;
  bit c, d, e, a, b, x, y, r, any, gate;
  bit [1:0] n;
  int t;
  assert property (@(posedge c) a ##1 @(posedge d) b |=> $past(x)) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic bit [9:0] trace [48] = '{
      10'b0001011011, 10'b0010111011, 10'b0001000100, 10'b0100101010, 10'b0100000100, 10'b0100110110,
      10'b0010101110, 10'b0001011111, 10'b0010011100, 10'b0100111011, 10'b0100111101, 10'b0100101011,
      10'b0010111101, 10'b0010011100, 10'b0100111011, 10'b0010010110, 10'b0010011000, 10'b0010111100,
      10'b0100011111, 10'b0100000001, 10'b0010000101, 10'b0001001001, 10'b0001101110, 10'b0100011101,
      10'b0100010010, 10'b0100110111, 10'b0001111110, 10'b0001110010, 10'b0100010100, 10'b0010101100,
      10'b0100111011, 10'b0001010100, 10'b0100111101, 10'b0010000100, 10'b0010110100, 10'b0010111011,
      10'b0001100010, 10'b0100100101, 10'b0010111010, 10'b0100101010, 10'b0010111000, 10'b0010111000,
      10'b0001011011, 10'b0100000010, 10'b0001010000, 10'b0100010101, 10'b0100111100, 10'b0100100111};
    {a, b, x, y, n} = trace[0][5:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][9]; gate = trace[i][7];
      if (i + 1 < $size(trace)) {a, b, x, y, n} <= trace[i + 1][5:0];
      d <= gate; c = trace[i][8]; any = 1; #0 e = trace[i][6];
      #5 {c, d, e, any} = 0;
    end
  end
endmodule
