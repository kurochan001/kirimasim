/*
:name: sva_multiclock_named_clocked_apart
:description: clocks through named sequences and properties, against the Annex F oracle
:tags: proc assert
:type: simulation
:lrm: 1800-2023 16.10 16.13 16.16.1 F.5.1
:oracle: spec
:spec_check: ai
:fourstate: no
:nondeterministic: no
:generator: gen_sva_multiclock_matrix.py@1
:top_module: top
:expected_stdout: @sva_multiclock_named_clocked_apart.expected
*/
module top;
  bit c, d, e, a, b, x, y, r, any, gate;
  bit [1:0] n;
  int t;
  sequence sd; @(posedge d) b ##1 x; endsequence
  assert property (@(posedge c) a |=> sd) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic bit [9:0] trace [48] = '{
      10'b0100111001, 10'b0100011001, 10'b0001001100, 10'b0100100111, 10'b0100001010, 10'b0100010000,
      10'b0100011000, 10'b0010101000, 10'b0100110111, 10'b0001110010, 10'b0001111100, 10'b0010111110,
      10'b0100111001, 10'b0010010010, 10'b0010100000, 10'b0010101101, 10'b0100001001, 10'b0001110011,
      10'b0100110110, 10'b0001111111, 10'b0001000000, 10'b0001101000, 10'b0010101100, 10'b0001110011,
      10'b0100011010, 10'b0100010001, 10'b0100111110, 10'b0100111111, 10'b0010101001, 10'b0010011111,
      10'b0100111111, 10'b0010001001, 10'b0001100100, 10'b0100111100, 10'b0010011111, 10'b0010100001,
      10'b0010000101, 10'b0010011001, 10'b0100110101, 10'b0010010000, 10'b0010010111, 10'b0001110010,
      10'b0100111101, 10'b0100011100, 10'b0100001100, 10'b0100101100, 10'b0001001011, 10'b0100110101};
    {a, b, x, y, n} = trace[0][5:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][9]; gate = trace[i][7];
      if (i + 1 < $size(trace)) {a, b, x, y, n} <= trace[i + 1][5:0];
      d <= gate; c = trace[i][8]; any = 1; #0 e = trace[i][6];
      #5 {c, d, e, any} = 0;
    end
  end
endmodule
