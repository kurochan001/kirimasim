/*
:name: sva_multiclock_if_else_later_apart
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
:expected_stdout: @sva_multiclock_if_else_later_apart.expected
*/
module top;
  bit c, d, e, a, b, x, y, r, any, gate;
  bit [1:0] n;
  int t;
  assert property (@(posedge c) a |=> @(posedge d) if (b) (@(posedge e) x) else (@(posedge c) y)) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic bit [9:0] trace [48] = '{
      10'b0100111100, 10'b0010001100, 10'b0010001001, 10'b0100101101, 10'b0100011101, 10'b0001100100,
      10'b0001110111, 10'b0100110010, 10'b0010011111, 10'b0100101001, 10'b0010110110, 10'b0100111111,
      10'b0100100100, 10'b0100001111, 10'b0010010110, 10'b0001110101, 10'b0100110100, 10'b0010011100,
      10'b0010000110, 10'b0100101110, 10'b0100111000, 10'b0100011110, 10'b0100011100, 10'b0100011101,
      10'b0010110001, 10'b0010011100, 10'b0100111001, 10'b0001110100, 10'b0001110111, 10'b0010100010,
      10'b0100010100, 10'b0100000000, 10'b0100100010, 10'b0100110100, 10'b0010010111, 10'b0010000110,
      10'b0010100110, 10'b0001100111, 10'b0001101011, 10'b0001111100, 10'b0001011011, 10'b0100101111,
      10'b0010101000, 10'b0100100101, 10'b0100001110, 10'b0001111100, 10'b0001100111, 10'b0100111101};
    {a, b, x, y, n} = trace[0][5:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][9]; gate = trace[i][7];
      if (i + 1 < $size(trace)) {a, b, x, y, n} <= trace[i + 1][5:0];
      d <= gate; c = trace[i][8]; any = 1; #0 e = trace[i][6];
      #5 {c, d, e, any} = 0;
    end
  end
endmodule
