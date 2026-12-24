/*
:name: sva_multiclock_s_nexttime_apart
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
:expected_stdout: @sva_multiclock_s_nexttime_apart.expected
*/
module top;
  bit c, d, e, a, b, x, y, r, any, gate;
  bit [1:0] n;
  int t;
  assert property (@(posedge c) a |=> @(posedge d) s_nexttime [2] (@(posedge c) b)) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic bit [9:0] trace [48] = '{
      10'b0010101100, 10'b0001111001, 10'b0010110111, 10'b0010110110, 10'b0001011001, 10'b0001001111,
      10'b0001011110, 10'b0100101010, 10'b0010000111, 10'b0100001100, 10'b0001011100, 10'b0010111000,
      10'b0010111110, 10'b0010011010, 10'b0010101000, 10'b0001111101, 10'b0001110111, 10'b0100110101,
      10'b0001100110, 10'b0010011100, 10'b0100111001, 10'b0100011010, 10'b0001011010, 10'b0100101101,
      10'b0001111001, 10'b0010101010, 10'b0001000001, 10'b0100111100, 10'b0010001000, 10'b0010111010,
      10'b0001011100, 10'b0100111000, 10'b0010001011, 10'b0010110111, 10'b0100000000, 10'b0010110101,
      10'b0100001010, 10'b0100001011, 10'b0001001101, 10'b0100101111, 10'b0010111110, 10'b0010111100,
      10'b0010111100, 10'b0001110101, 10'b0010101101, 10'b0010000010, 10'b0010111010, 10'b0100001111};
    {a, b, x, y, n} = trace[0][5:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][9]; gate = trace[i][7];
      if (i + 1 < $size(trace)) {a, b, x, y, n} <= trace[i + 1][5:0];
      d <= gate; c = trace[i][8]; any = 1; #0 e = trace[i][6];
      #5 {c, d, e, any} = 0;
    end
  end
endmodule
