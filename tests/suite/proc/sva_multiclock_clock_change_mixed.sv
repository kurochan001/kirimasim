/*
:name: sva_multiclock_clock_change_mixed
:description: one form of the second clock, against the Annex F oracle
:tags: proc assert
:type: simulation
:lrm: 1800-2023 16.10 16.13 16.16.1 F.5.1
:oracle: spec
:spec_check: ai
:fourstate: no
:nondeterministic: no
:generator: gen_sva_multiclock_matrix.py@1
:top_module: top
:expected_stdout: @sva_multiclock_clock_change_mixed.expected
*/
module top;
  bit c, d, e, a, b, x, y, r, any, gate;
  bit [1:0] n;
  int t;
  bit dt;
  always @(posedge d) dt = !dt;
  assert property (@(posedge c) a ##1 @(dt) b |=> @(posedge c) x) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic bit [9:0] trace [48] = '{
      10'b0010100110, 10'b0101110110, 10'b0101001111, 10'b0100001001, 10'b0101011110, 10'b0100101101,
      10'b0001110011, 10'b0101011100, 10'b0110111001, 10'b0001101001, 10'b0001100111, 10'b0100001110,
      10'b0101100101, 10'b0001110000, 10'b0100111111, 10'b0011100100, 10'b0111011111, 10'b0001101100,
      10'b0011101101, 10'b0110101011, 10'b0111100101, 10'b0100000101, 10'b0001111111, 10'b0010010001,
      10'b0010111001, 10'b0110001010, 10'b0101100101, 10'b0001111101, 10'b0111010111, 10'b0111101110,
      10'b0011111101, 10'b0001011111, 10'b0111101101, 10'b0010101110, 10'b0101011010, 10'b0110111001,
      10'b0111000110, 10'b0100001101, 10'b0110110110, 10'b0111001011, 10'b0110010011, 10'b0010010111,
      10'b0101011100, 10'b0101011111, 10'b0001100011, 10'b0101101111, 10'b0001000000, 10'b0100110001};
    {a, b, x, y, n} = trace[0][5:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][9]; gate = trace[i][7];
      if (i + 1 < $size(trace)) {a, b, x, y, n} <= trace[i + 1][5:0];
      d <= gate; c = trace[i][8]; any = 1; #0 e = trace[i][6];
      #5 {c, d, e, any} = 0;
    end
  end
endmodule
