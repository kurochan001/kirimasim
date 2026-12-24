/*
:name: sva_multiclock_clock_default_apart
:description: a leading clock from the default clocking, against the Annex F oracle
:tags: proc assert
:type: simulation
:lrm: 1800-2023 16.10 16.13 16.16.1 F.5.1
:oracle: spec
:spec_check: ai
:fourstate: no
:nondeterministic: no
:generator: gen_sva_multiclock_matrix.py@1
:top_module: top
:expected_stdout: @sva_multiclock_clock_default_apart.expected
*/
module top;
  bit c, d, e, a, b, x, y, r, any, gate;
  bit [1:0] n;
  int t;
  default clocking cc @(posedge c); endclocking
  assert property (a ##1 @(posedge d) b |=> @(posedge c) x) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic bit [9:0] trace [48] = '{
      10'b0010110101, 10'b0100111110, 10'b0010111001, 10'b0001110111, 10'b0100001111, 10'b0001011000,
      10'b0010110111, 10'b0010101011, 10'b0100011101, 10'b0010000011, 10'b0010101101, 10'b0100100111,
      10'b0001111110, 10'b0100100110, 10'b0010011101, 10'b0010111010, 10'b0010110111, 10'b0010111101,
      10'b0001111011, 10'b0010110111, 10'b0010111011, 10'b0100101010, 10'b0100111011, 10'b0010011001,
      10'b0001000110, 10'b0100110011, 10'b0001101000, 10'b0100101101, 10'b0001111000, 10'b0010101001,
      10'b0100111110, 10'b0001111111, 10'b0100000011, 10'b0010111011, 10'b0001110000, 10'b0100010001,
      10'b0001011000, 10'b0010111100, 10'b0001111011, 10'b0100111001, 10'b0100101001, 10'b0010111111,
      10'b0100010001, 10'b0100110111, 10'b0010110111, 10'b0100111111, 10'b0010111001, 10'b0100001011};
    {a, b, x, y, n} = trace[0][5:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][9]; gate = trace[i][7];
      if (i + 1 < $size(trace)) {a, b, x, y, n} <= trace[i + 1][5:0];
      d <= gate; c = trace[i][8]; any = 1; #0 e = trace[i][6];
      #5 {c, d, e, any} = 0;
    end
  end
endmodule
