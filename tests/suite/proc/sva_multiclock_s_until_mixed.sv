/*
:name: sva_multiclock_s_until_mixed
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
:expected_stdout: @sva_multiclock_s_until_mixed.expected
*/
module top;
  bit c, d, e, a, b, x, y, r, any, gate;
  bit [1:0] n;
  int t;
  assert property (@(posedge c) (@(posedge d) (b || x)) s_until (@(posedge e) a)) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic bit [9:0] trace [48] = '{
      10'b0111101100, 10'b0110001000, 10'b0101111010, 10'b0010100000, 10'b0010000000, 10'b0011001011,
      10'b0110100000, 10'b0101110111, 10'b0111010011, 10'b0110111011, 10'b0111111111, 10'b0101111100,
      10'b0111100101, 10'b0010100001, 10'b0001100010, 10'b0100101111, 10'b0001110110, 10'b0110011100,
      10'b0010111011, 10'b0100100111, 10'b0011111001, 10'b0001100011, 10'b0010011101, 10'b0111110011,
      10'b0001011111, 10'b0100011000, 10'b0101100010, 10'b0110111100, 10'b0010111000, 10'b0001110010,
      10'b0100111001, 10'b0101011011, 10'b0111001100, 10'b0101111001, 10'b0111101000, 10'b0100111100,
      10'b0001101101, 10'b0100111110, 10'b0111110001, 10'b0111011111, 10'b0111010001, 10'b0100111000,
      10'b0110011001, 10'b0110011000, 10'b0111101010, 10'b0110001111, 10'b0111100111, 10'b0011101111};
    {a, b, x, y, n} = trace[0][5:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][9]; gate = trace[i][7];
      if (i + 1 < $size(trace)) {a, b, x, y, n} <= trace[i + 1][5:0];
      d <= gate; c = trace[i][8]; any = 1; #0 e = trace[i][6];
      #5 {c, d, e, any} = 0;
    end
  end
endmodule
