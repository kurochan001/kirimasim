/*
:name: sva_multiclock_clock_terms_apart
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
:expected_stdout: @sva_multiclock_clock_terms_apart.expected
*/
module top;
  bit c, d, e, a, b, x, y, r, any, gate;
  bit [1:0] n;
  int t;
  bit sel;
  wire d1 = d && sel, d2 = d && !sel;
  always @(negedge d) sel = !sel;
  assert property (@(posedge c) a ##1 @(posedge d1 or posedge d2) b |=> @(posedge c) x) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic bit [9:0] trace [48] = '{
      10'b0100110000, 10'b0010011101, 10'b0001011011, 10'b0010010001, 10'b0001101010, 10'b0100011111,
      10'b0100001111, 10'b0001101110, 10'b0010110000, 10'b0010101010, 10'b0100111110, 10'b0100011100,
      10'b0010111100, 10'b0100111101, 10'b0100101101, 10'b0100000001, 10'b0010111011, 10'b0010110101,
      10'b0010000010, 10'b0100111001, 10'b0100100100, 10'b0010101101, 10'b0100100101, 10'b0100000101,
      10'b0010010100, 10'b0100110101, 10'b0010111110, 10'b0010111101, 10'b0100011110, 10'b0100111001,
      10'b0010011111, 10'b0100111001, 10'b0100100101, 10'b0100001000, 10'b0100001100, 10'b0100011101,
      10'b0100100000, 10'b0100100110, 10'b0100111000, 10'b0010000011, 10'b0010010011, 10'b0010100100,
      10'b0010010000, 10'b0100011100, 10'b0001111001, 10'b0010011010, 10'b0010001001, 10'b0010110000};
    {a, b, x, y, n} = trace[0][5:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][9]; gate = trace[i][7];
      if (i + 1 < $size(trace)) {a, b, x, y, n} <= trace[i + 1][5:0];
      d <= gate; c = trace[i][8]; any = 1; #0 e = trace[i][6];
      #5 {c, d, e, any} = 0;
    end
  end
endmodule
