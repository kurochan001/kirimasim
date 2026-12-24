/*
:name: sva_multiclock_nonoverlap_followed_mixed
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
:expected_stdout: @sva_multiclock_nonoverlap_followed_mixed.expected
*/
module top;
  bit c, d, e, a, b, x, y, r, any, gate;
  bit [1:0] n;
  int t;
  assert property (@(posedge c) a #=# @(posedge d) b) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic bit [9:0] trace [48] = '{
      10'b0011001101, 10'b0010010000, 10'b0101111011, 10'b0110111111, 10'b0100001000, 10'b0101101000,
      10'b0111110101, 10'b0011111010, 10'b0110110010, 10'b0010101110, 10'b0110011101, 10'b0100011100,
      10'b0010001101, 10'b0101101010, 10'b0001010110, 10'b0011111111, 10'b0110111010, 10'b0101101011,
      10'b0110100111, 10'b0011111010, 10'b0101001101, 10'b0111111111, 10'b0010111111, 10'b0011100110,
      10'b0111101111, 10'b0100010100, 10'b0001111101, 10'b0011001101, 10'b0001111010, 10'b0001101001,
      10'b0010110000, 10'b0011110101, 10'b0010110001, 10'b0101100001, 10'b0100101110, 10'b0010010100,
      10'b0110111100, 10'b0001011101, 10'b0111100101, 10'b0010111010, 10'b0001010010, 10'b0101011110,
      10'b0101011001, 10'b0010111000, 10'b0001101100, 10'b0001110001, 10'b0011011101, 10'b0111101010};
    {a, b, x, y, n} = trace[0][5:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][9]; gate = trace[i][7];
      if (i + 1 < $size(trace)) {a, b, x, y, n} <= trace[i + 1][5:0];
      d <= gate; c = trace[i][8]; any = 1; #0 e = trace[i][6];
      #5 {c, d, e, any} = 0;
    end
  end
endmodule
