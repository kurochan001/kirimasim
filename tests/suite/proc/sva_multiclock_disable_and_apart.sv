/*
:name: sva_multiclock_disable_and_apart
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
:expected_stdout: @sva_multiclock_disable_and_apart.expected
*/
module top;
  bit c, d, e, a, b, x, y, r, any, gate;
  bit [1:0] n;
  int t;
  assert property (@(posedge c) disable iff (r) a |=> (@(posedge d) b) and (@(posedge e) x)) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic bit [9:0] trace [48] = '{
      10'b0010101011, 10'b0100100010, 10'b0010010111, 10'b0010111101, 10'b0100101001, 10'b0100110111,
      10'b0001110111, 10'b0100101101, 10'b0100111001, 10'b0100010110, 10'b0001011110, 10'b0001111001,
      10'b0100001001, 10'b0100011011, 10'b1100111101, 10'b0001010110, 10'b0010111001, 10'b0100101111,
      10'b0010010101, 10'b0001010100, 10'b0001101101, 10'b0100110010, 10'b0100000001, 10'b1100111000,
      10'b0010111110, 10'b0100010001, 10'b0010001100, 10'b0100011001, 10'b1100100100, 10'b0010100011,
      10'b0100110100, 10'b0010100100, 10'b0001001100, 10'b0100011100, 10'b0010111010, 10'b0100001010,
      10'b1010010111, 10'b0010001111, 10'b0010011110, 10'b0010011101, 10'b0010101000, 10'b0010010101,
      10'b0100110110, 10'b0010100000, 10'b0010110101, 10'b0010001110, 10'b0010010111, 10'b0010000111};
    {a, b, x, y, n} = trace[0][5:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][9]; gate = trace[i][7];
      if (i + 1 < $size(trace)) {a, b, x, y, n} <= trace[i + 1][5:0];
      d <= gate; c = trace[i][8]; any = 1; #0 e = trace[i][6];
      #5 {c, d, e, any} = 0;
    end
  end
endmodule
