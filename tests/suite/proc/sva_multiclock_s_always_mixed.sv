/*
:name: sva_multiclock_s_always_mixed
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
:expected_stdout: @sva_multiclock_s_always_mixed.expected
*/
module top;
  bit c, d, e, a, b, x, y, r, any, gate;
  bit [1:0] n;
  int t;
  assert property (@(posedge c) s_always [0:2] (@(posedge d) (b || x))) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic bit [9:0] trace [48] = '{
      10'b0101001000, 10'b0111101110, 10'b0111111010, 10'b0010110000, 10'b0110101100, 10'b0001110000,
      10'b0010100001, 10'b0011000100, 10'b0010011001, 10'b0111110100, 10'b0001111101, 10'b0111110001,
      10'b0110111111, 10'b0001110111, 10'b0110101111, 10'b0110101000, 10'b0111111001, 10'b0010100000,
      10'b0100111011, 10'b0110101100, 10'b0010101011, 10'b0100011010, 10'b0001110001, 10'b0101001101,
      10'b0001011000, 10'b0010001110, 10'b0101101010, 10'b0101111001, 10'b0111011101, 10'b0100001110,
      10'b0100111100, 10'b0110000001, 10'b0101111101, 10'b0010010110, 10'b0001010110, 10'b0101011100,
      10'b0100101100, 10'b0100001011, 10'b0010111011, 10'b0001101101, 10'b0101111011, 10'b0111001110,
      10'b0111010000, 10'b0001000111, 10'b0001011001, 10'b0010010010, 10'b0001101110, 10'b0101000101};
    {a, b, x, y, n} = trace[0][5:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][9]; gate = trace[i][7];
      if (i + 1 < $size(trace)) {a, b, x, y, n} <= trace[i + 1][5:0];
      d <= gate; c = trace[i][8]; any = 1; #0 e = trace[i][6];
      #5 {c, d, e, any} = 0;
    end
  end
endmodule
