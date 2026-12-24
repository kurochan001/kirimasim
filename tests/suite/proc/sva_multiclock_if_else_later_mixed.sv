/*
:name: sva_multiclock_if_else_later_mixed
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
:expected_stdout: @sva_multiclock_if_else_later_mixed.expected
*/
module top;
  bit c, d, e, a, b, x, y, r, any, gate;
  bit [1:0] n;
  int t;
  assert property (@(posedge c) a |=> @(posedge d) if (b) (@(posedge e) x) else (@(posedge c) y)) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic bit [9:0] trace [48] = '{
      10'b0111010001, 10'b0011011100, 10'b0001011101, 10'b0111010100, 10'b0101010011, 10'b0101110111,
      10'b0011001101, 10'b0010110001, 10'b0011011100, 10'b0101001011, 10'b0001001011, 10'b0110101011,
      10'b0001111010, 10'b0011100010, 10'b0011001101, 10'b0011100101, 10'b0111100100, 10'b0110110110,
      10'b0111000001, 10'b0101100000, 10'b0101001101, 10'b0011011111, 10'b0110011110, 10'b0010000101,
      10'b0110111100, 10'b0110110111, 10'b0100001110, 10'b0001101100, 10'b0011011101, 10'b0110111110,
      10'b0110100101, 10'b0111000100, 10'b0111111110, 10'b0001011010, 10'b0010011001, 10'b0110001100,
      10'b0101001110, 10'b0010101101, 10'b0011111001, 10'b0010010011, 10'b0010010000, 10'b0110101010,
      10'b0011111001, 10'b0111100100, 10'b0011001110, 10'b0101101110, 10'b0011110001, 10'b0011010111};
    {a, b, x, y, n} = trace[0][5:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][9]; gate = trace[i][7];
      if (i + 1 < $size(trace)) {a, b, x, y, n} <= trace[i + 1][5:0];
      d <= gate; c = trace[i][8]; any = 1; #0 e = trace[i][6];
      #5 {c, d, e, any} = 0;
    end
  end
endmodule
