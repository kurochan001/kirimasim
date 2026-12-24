/*
:name: sva_multiclock_nonoverlap_twice_mixed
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
:expected_stdout: @sva_multiclock_nonoverlap_twice_mixed.expected
*/
module top;
  bit c, d, e, a, b, x, y, r, any, gate;
  bit [1:0] n;
  int t;
  assert property (@(posedge c) a |=> @(posedge d) b |=> @(posedge e) x) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic bit [9:0] trace [48] = '{
      10'b0101110110, 10'b0111111011, 10'b0111110001, 10'b0110010001, 10'b0100111011, 10'b0111011100,
      10'b0110111011, 10'b0100101111, 10'b0010001111, 10'b0110111010, 10'b0001010110, 10'b0111111101,
      10'b0001101001, 10'b0010110100, 10'b0111111000, 10'b0110011010, 10'b0100011011, 10'b0101111001,
      10'b0011110110, 10'b0010110111, 10'b0011110011, 10'b0001100100, 10'b0010101001, 10'b0001110000,
      10'b0100011101, 10'b0010100110, 10'b0011011110, 10'b0011011111, 10'b0011010000, 10'b0100010101,
      10'b0001101011, 10'b0011101100, 10'b0001011111, 10'b0011100111, 10'b0111011110, 10'b0100110100,
      10'b0001101100, 10'b0101110000, 10'b0011111011, 10'b0011001101, 10'b0111110101, 10'b0001110110,
      10'b0011011010, 10'b0101010000, 10'b0100001011, 10'b0101111000, 10'b0111101100, 10'b0001101101};
    {a, b, x, y, n} = trace[0][5:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][9]; gate = trace[i][7];
      if (i + 1 < $size(trace)) {a, b, x, y, n} <= trace[i + 1][5:0];
      d <= gate; c = trace[i][8]; any = 1; #0 e = trace[i][6];
      #5 {c, d, e, any} = 0;
    end
  end
endmodule
