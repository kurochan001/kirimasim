/*
:name: sva_multiclock_and_first_apart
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
:expected_stdout: @sva_multiclock_and_first_apart.expected
*/
module top;
  bit c, d, e, a, b, x, y, r, any, gate;
  bit [1:0] n;
  int t;
  assert property (@(posedge c) (a and (b ##1 x)) ##1 @(posedge d) y) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic bit [9:0] trace [48] = '{
      10'b0100101111, 10'b0010011101, 10'b0100111001, 10'b0010000001, 10'b0001110001, 10'b0010001100,
      10'b0001110000, 10'b0100000110, 10'b0010010101, 10'b0100100111, 10'b0100001100, 10'b0100101001,
      10'b0010101101, 10'b0100011001, 10'b0001101011, 10'b0001111011, 10'b0010110111, 10'b0100100010,
      10'b0100100011, 10'b0010011101, 10'b0100110111, 10'b0010110101, 10'b0010101111, 10'b0001101111,
      10'b0100000100, 10'b0100111001, 10'b0010110010, 10'b0100110000, 10'b0001001001, 10'b0010010110,
      10'b0010000100, 10'b0010001110, 10'b0100011100, 10'b0100110000, 10'b0010011010, 10'b0100001011,
      10'b0100001101, 10'b0100111101, 10'b0100000111, 10'b0010110010, 10'b0010010100, 10'b0001110000,
      10'b0010111111, 10'b0010101110, 10'b0100011100, 10'b0010101000, 10'b0001010000, 10'b0010110001};
    {a, b, x, y, n} = trace[0][5:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][9]; gate = trace[i][7];
      if (i + 1 < $size(trace)) {a, b, x, y, n} <= trace[i + 1][5:0];
      d <= gate; c = trace[i][8]; any = 1; #0 e = trace[i][6];
      #5 {c, d, e, any} = 0;
    end
  end
endmodule
