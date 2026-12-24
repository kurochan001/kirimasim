/*
:name: sva_multiclock_and_mixed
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
:expected_stdout: @sva_multiclock_and_mixed.expected
*/
module top;
  bit c, d, e, a, b, x, y, r, any, gate;
  bit [1:0] n;
  int t;
  assert property (@(posedge c) a |=> (@(posedge d) b) and (@(posedge e) x)) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic bit [9:0] trace [48] = '{
      10'b0111101101, 10'b0110111111, 10'b0011010011, 10'b0101011110, 10'b0001010110, 10'b0100111001,
      10'b0110110100, 10'b0001011001, 10'b0011111110, 10'b0001001101, 10'b0011111000, 10'b0010011100,
      10'b0010101111, 10'b0101000110, 10'b0010110100, 10'b0010011101, 10'b0100000000, 10'b0101111101,
      10'b0111011110, 10'b0010110101, 10'b0110110111, 10'b0010101000, 10'b0110110111, 10'b0110110000,
      10'b0100110100, 10'b0011101101, 10'b0011001011, 10'b0010111101, 10'b0100101111, 10'b0011010110,
      10'b0111001000, 10'b0010101111, 10'b0100111111, 10'b0001111100, 10'b0111011010, 10'b0111100111,
      10'b0101111011, 10'b0111100011, 10'b0001101000, 10'b0011000110, 10'b0010101100, 10'b0111001011,
      10'b0101011100, 10'b0111001000, 10'b0100101100, 10'b0001011110, 10'b0010111100, 10'b0101111101};
    {a, b, x, y, n} = trace[0][5:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][9]; gate = trace[i][7];
      if (i + 1 < $size(trace)) {a, b, x, y, n} <= trace[i + 1][5:0];
      d <= gate; c = trace[i][8]; any = 1; #0 e = trace[i][6];
      #5 {c, d, e, any} = 0;
    end
  end
endmodule
