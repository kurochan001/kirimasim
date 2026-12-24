/*
:name: sva_multiclock_disable_concat_apart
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
:expected_stdout: @sva_multiclock_disable_concat_apart.expected
*/
module top;
  bit c, d, e, a, b, x, y, r, any, gate;
  bit [1:0] n;
  int t;
  assert property (@(posedge c) disable iff (r) a ##1 @(posedge d) b) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic bit [9:0] trace [48] = '{
      10'b0010000110, 10'b0010011111, 10'b0010001111, 10'b0100101100, 10'b0100111010, 10'b0010101101,
      10'b0001011101, 10'b0100111000, 10'b0100101110, 10'b0100101100, 10'b0010011000, 10'b0100111011,
      10'b0010101110, 10'b0010000001, 10'b0010100011, 10'b0010100100, 10'b0010111110, 10'b1100101111,
      10'b0100010101, 10'b0100011111, 10'b0100010010, 10'b0010100100, 10'b0100101011, 10'b0001100001,
      10'b0010011100, 10'b1100100001, 10'b0100111110, 10'b0001010000, 10'b0100111011, 10'b0010110111,
      10'b0010110110, 10'b0100001101, 10'b0100111110, 10'b0001101110, 10'b0010100100, 10'b1100111110,
      10'b0100111010, 10'b0010100010, 10'b1100111000, 10'b0001010110, 10'b0100010000, 10'b0100011100,
      10'b0100001010, 10'b0001101100, 10'b0010011100, 10'b0100101100, 10'b0010101010, 10'b0010000000};
    {a, b, x, y, n} = trace[0][5:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][9]; gate = trace[i][7];
      if (i + 1 < $size(trace)) {a, b, x, y, n} <= trace[i + 1][5:0];
      d <= gate; c = trace[i][8]; any = 1; #0 e = trace[i][6];
      #5 {c, d, e, any} = 0;
    end
  end
endmodule
