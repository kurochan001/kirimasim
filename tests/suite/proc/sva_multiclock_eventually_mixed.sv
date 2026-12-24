/*
:name: sva_multiclock_eventually_mixed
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
:expected_stdout: @sva_multiclock_eventually_mixed.expected
*/
module top;
  bit c, d, e, a, b, x, y, r, any, gate;
  bit [1:0] n;
  int t;
  assert property (@(posedge c) eventually [0:1] (@(posedge d) b)) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic bit [9:0] trace [48] = '{
      10'b0001110110, 10'b0001010000, 10'b0110110101, 10'b0110000010, 10'b0100111100, 10'b0001110111,
      10'b0101101101, 10'b0111110111, 10'b0001101000, 10'b0110110010, 10'b0101000001, 10'b0111111000,
      10'b0111010000, 10'b0010111011, 10'b0011000101, 10'b0001011100, 10'b0100110001, 10'b0110101100,
      10'b0111000011, 10'b0110101001, 10'b0100010100, 10'b0111001110, 10'b0111001110, 10'b0001110101,
      10'b0001110100, 10'b0110111111, 10'b0101100011, 10'b0111101000, 10'b0010111111, 10'b0110000100,
      10'b0101011010, 10'b0111011100, 10'b0010111101, 10'b0001110000, 10'b0001110111, 10'b0110000001,
      10'b0100110100, 10'b0100001001, 10'b0111001100, 10'b0011011100, 10'b0011100010, 10'b0111111011,
      10'b0110111101, 10'b0011001000, 10'b0110110101, 10'b0100111100, 10'b0001111111, 10'b0111010000};
    {a, b, x, y, n} = trace[0][5:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][9]; gate = trace[i][7];
      if (i + 1 < $size(trace)) {a, b, x, y, n} <= trace[i + 1][5:0];
      d <= gate; c = trace[i][8]; any = 1; #0 e = trace[i][6];
      #5 {c, d, e, any} = 0;
    end
  end
endmodule
