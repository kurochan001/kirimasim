/*
:name: sva_multiclock_sampled_rose_fell_mixed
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
:expected_stdout: @sva_multiclock_sampled_rose_fell_mixed.expected
*/
module top;
  bit c, d, e, a, b, x, y, r, any, gate;
  bit [1:0] n;
  int t;
  assert property (@(posedge c) $rose(a) |=> @(posedge d) $fell(b)) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic bit [9:0] trace [48] = '{
      10'b0101111111, 10'b0111001100, 10'b0010011011, 10'b0010100101, 10'b0001111011, 10'b0011101110,
      10'b0100111110, 10'b0010110110, 10'b0111110101, 10'b0101001100, 10'b0011000011, 10'b0111101100,
      10'b0111100010, 10'b0101011100, 10'b0011011100, 10'b0110111110, 10'b0110001010, 10'b0010001011,
      10'b0001001010, 10'b0101111001, 10'b0111001111, 10'b0100110111, 10'b0110011101, 10'b0100111100,
      10'b0011100010, 10'b0101110001, 10'b0110011110, 10'b0100001110, 10'b0001010010, 10'b0101110100,
      10'b0101011101, 10'b0110111100, 10'b0110110110, 10'b0110111100, 10'b0110010101, 10'b0011101010,
      10'b0010111011, 10'b0101001111, 10'b0100111111, 10'b0111011010, 10'b0111001111, 10'b0111110111,
      10'b0110001001, 10'b0011101011, 10'b0001101101, 10'b0110001011, 10'b0011111111, 10'b0100100111};
    {a, b, x, y, n} = trace[0][5:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][9]; gate = trace[i][7];
      if (i + 1 < $size(trace)) {a, b, x, y, n} <= trace[i + 1][5:0];
      d <= gate; c = trace[i][8]; any = 1; #0 e = trace[i][6];
      #5 {c, d, e, any} = 0;
    end
  end
endmodule
