/*
:name: sva_multiclock_or_clocks_mixed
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
:expected_stdout: @sva_multiclock_or_clocks_mixed.expected
*/
module top;
  bit c, d, e, a, b, x, y, r, any, gate;
  bit [1:0] n;
  int t;
  assert property (@(posedge c) a |=> (@(posedge d) b) or (@(posedge e) x ##1 y)) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic bit [9:0] trace [48] = '{
      10'b0010111110, 10'b0001110100, 10'b0111011010, 10'b0101000000, 10'b0001000100, 10'b0111101101,
      10'b0001100001, 10'b0001010101, 10'b0001001111, 10'b0010111011, 10'b0001101111, 10'b0001101001,
      10'b0110001110, 10'b0111101001, 10'b0010010110, 10'b0111110011, 10'b0100001010, 10'b0101111100,
      10'b0100000100, 10'b0111010010, 10'b0111001111, 10'b0111110111, 10'b0101100001, 10'b0010100111,
      10'b0110100010, 10'b0110100001, 10'b0010010011, 10'b0111100001, 10'b0010101101, 10'b0011111000,
      10'b0101011011, 10'b0011101101, 10'b0111110000, 10'b0010010000, 10'b0011111011, 10'b0101100100,
      10'b0101101110, 10'b0111001101, 10'b0110110100, 10'b0011001001, 10'b0100011100, 10'b0101111000,
      10'b0100011011, 10'b0011110011, 10'b0110011100, 10'b0110101101, 10'b0001100111, 10'b0101111100};
    {a, b, x, y, n} = trace[0][5:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][9]; gate = trace[i][7];
      if (i + 1 < $size(trace)) {a, b, x, y, n} <= trace[i + 1][5:0];
      d <= gate; c = trace[i][8]; any = 1; #0 e = trace[i][6];
      #5 {c, d, e, any} = 0;
    end
  end
endmodule
