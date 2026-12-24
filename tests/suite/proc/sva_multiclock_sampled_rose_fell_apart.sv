/*
:name: sva_multiclock_sampled_rose_fell_apart
:description: sampled value functions on the clocks that flow to them, against the Annex F oracle
:tags: proc assert
:type: simulation
:lrm: 1800-2023 16.10 16.13 16.16.1 F.5.1
:oracle: spec
:spec_check: ai
:fourstate: no
:nondeterministic: no
:generator: gen_sva_multiclock_matrix.py@1
:top_module: top
:expected_stdout: @sva_multiclock_sampled_rose_fell_apart.expected
*/
module top;
  bit c, d, e, a, b, x, y, r, any, gate;
  bit [1:0] n;
  int t;
  assert property (@(posedge c) $rose(a) |=> @(posedge d) $fell(b)) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic bit [9:0] trace [48] = '{
      10'b0100001100, 10'b0010110101, 10'b0100100001, 10'b0001110110, 10'b0100101011, 10'b0100001110,
      10'b0100101011, 10'b0001010010, 10'b0100010100, 10'b0001101000, 10'b0100101001, 10'b0001110001,
      10'b0100101101, 10'b0100000100, 10'b0010100100, 10'b0010011111, 10'b0001111111, 10'b0010010000,
      10'b0100100000, 10'b0010100110, 10'b0100111110, 10'b0100000101, 10'b0010110011, 10'b0100101001,
      10'b0010011111, 10'b0010011000, 10'b0001110110, 10'b0100100111, 10'b0001110100, 10'b0100110010,
      10'b0100000110, 10'b0010000101, 10'b0001101111, 10'b0010111110, 10'b0100110011, 10'b0010111000,
      10'b0100111110, 10'b0010111110, 10'b0001001000, 10'b0010001101, 10'b0010001001, 10'b0001001111,
      10'b0001011010, 10'b0100011001, 10'b0001010101, 10'b0010101110, 10'b0010001111, 10'b0010011111};
    {a, b, x, y, n} = trace[0][5:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][9]; gate = trace[i][7];
      if (i + 1 < $size(trace)) {a, b, x, y, n} <= trace[i + 1][5:0];
      d <= gate; c = trace[i][8]; any = 1; #0 e = trace[i][6];
      #5 {c, d, e, any} = 0;
    end
  end
endmodule
