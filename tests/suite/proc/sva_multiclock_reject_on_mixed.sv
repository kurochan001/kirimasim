/*
:name: sva_multiclock_reject_on_mixed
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
:expected_stdout: @sva_multiclock_reject_on_mixed.expected
*/
module top;
  bit c, d, e, a, b, x, y, r, any, gate;
  bit [1:0] n;
  int t;
  assert property (@(posedge c) a |=> @(posedge d) sync_reject_on (x) (b ##1 1 ##1 @(posedge e) y)) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic bit [9:0] trace [48] = '{
      10'b0001000111, 10'b0111111100, 10'b0100010011, 10'b0101001011, 10'b0010111010, 10'b0100001110,
      10'b0001111110, 10'b0101010111, 10'b0111111110, 10'b0110101001, 10'b0001000111, 10'b0010001111,
      10'b0001001100, 10'b0100111100, 10'b0111001100, 10'b0111010011, 10'b0100010101, 10'b0110110101,
      10'b0001111011, 10'b0011111001, 10'b0101111110, 10'b0111011100, 10'b0100010001, 10'b0001100111,
      10'b0010111100, 10'b0101001100, 10'b0111000111, 10'b0110111011, 10'b0011100110, 10'b0001101010,
      10'b0001111011, 10'b0011111110, 10'b0011100101, 10'b0001111010, 10'b0011010011, 10'b0110111001,
      10'b0100000000, 10'b0011110001, 10'b0100001100, 10'b0110101101, 10'b0001110001, 10'b0101000110,
      10'b0011111011, 10'b0110010101, 10'b0111100100, 10'b0101110010, 10'b0011101100, 10'b0111111111};
    {a, b, x, y, n} = trace[0][5:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][9]; gate = trace[i][7];
      if (i + 1 < $size(trace)) {a, b, x, y, n} <= trace[i + 1][5:0];
      d <= gate; c = trace[i][8]; any = 1; #0 e = trace[i][6];
      #5 {c, d, e, any} = 0;
    end
  end
endmodule
