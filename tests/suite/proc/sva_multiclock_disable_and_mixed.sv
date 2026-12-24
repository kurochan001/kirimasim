/*
:name: sva_multiclock_disable_and_mixed
:description: a disable condition of a property on several clocks, against the Annex F oracle
:tags: proc assert
:type: simulation
:lrm: 1800-2023 16.10 16.13 16.16.1 F.5.1
:oracle: spec
:spec_check: ai
:fourstate: no
:nondeterministic: no
:generator: gen_sva_multiclock_matrix.py@1
:top_module: top
:expected_stdout: @sva_multiclock_disable_and_mixed.expected
*/
module top;
  bit c, d, e, a, b, x, y, r, any, gate;
  bit [1:0] n;
  int t;
  assert property (@(posedge c) disable iff (r) a |=> (@(posedge d) b) and (@(posedge e) x)) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic bit [9:0] trace [48] = '{
      10'b0111011100, 10'b0100101010, 10'b0100001101, 10'b0110100110, 10'b0111010110, 10'b0010111110,
      10'b0111110010, 10'b0011101100, 10'b0100010100, 10'b1110110010, 10'b1101011111, 10'b0100011001,
      10'b0011010100, 10'b0010011011, 10'b0111100110, 10'b0001010011, 10'b0111101010, 10'b0011010110,
      10'b1001001111, 10'b0111001011, 10'b0001101100, 10'b0111111111, 10'b0111100010, 10'b0011110001,
      10'b0101100101, 10'b1011010110, 10'b0100111111, 10'b0101111000, 10'b0001011111, 10'b0001101001,
      10'b0101010110, 10'b0001110010, 10'b0011101110, 10'b0010000000, 10'b0101001101, 10'b0101001000,
      10'b0111111010, 10'b0010111110, 10'b0001100001, 10'b0010110111, 10'b0101101100, 10'b0111011010,
      10'b0111011111, 10'b0100001101, 10'b0001011100, 10'b0111001011, 10'b0001001111, 10'b0101101110};
    {a, b, x, y, n} = trace[0][5:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][9]; gate = trace[i][7];
      if (i + 1 < $size(trace)) {a, b, x, y, n} <= trace[i + 1][5:0];
      d <= gate; c = trace[i][8]; any = 1; #0 e = trace[i][6];
      #5 {c, d, e, any} = 0;
    end
  end
endmodule
