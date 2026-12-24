/*
:name: sva_multiclock_followed_apart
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
:expected_stdout: @sva_multiclock_followed_apart.expected
*/
module top;
  bit c, d, e, a, b, x, y, r, any, gate;
  bit [1:0] n;
  int t;
  assert property (@(posedge c) a #-# @(posedge d) b) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic bit [9:0] trace [48] = '{
      10'b0010010010, 10'b0010110100, 10'b0100110100, 10'b0010101101, 10'b0100010111, 10'b0010101001,
      10'b0010011100, 10'b0010100110, 10'b0010110001, 10'b0010111101, 10'b0010110011, 10'b0001011000,
      10'b0010001010, 10'b0010011111, 10'b0010111010, 10'b0010111001, 10'b0010110000, 10'b0100010010,
      10'b0100101100, 10'b0100111111, 10'b0001111100, 10'b0100111010, 10'b0010111000, 10'b0001111101,
      10'b0001010010, 10'b0010010001, 10'b0100101011, 10'b0100110110, 10'b0001101101, 10'b0100001100,
      10'b0100011010, 10'b0001001110, 10'b0010101100, 10'b0010111101, 10'b0100110101, 10'b0100101001,
      10'b0010010100, 10'b0010011011, 10'b0001110111, 10'b0010111001, 10'b0001000101, 10'b0010001110,
      10'b0010011001, 10'b0100010111, 10'b0010110111, 10'b0010111011, 10'b0100111011, 10'b0100111101};
    {a, b, x, y, n} = trace[0][5:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][9]; gate = trace[i][7];
      if (i + 1 < $size(trace)) {a, b, x, y, n} <= trace[i + 1][5:0];
      d <= gate; c = trace[i][8]; any = 1; #0 e = trace[i][6];
      #5 {c, d, e, any} = 0;
    end
  end
endmodule
