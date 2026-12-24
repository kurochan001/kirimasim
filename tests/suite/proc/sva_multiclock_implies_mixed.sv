/*
:name: sva_multiclock_implies_mixed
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
:expected_stdout: @sva_multiclock_implies_mixed.expected
*/
module top;
  bit c, d, e, a, b, x, y, r, any, gate;
  bit [1:0] n;
  int t;
  assert property (@(posedge c) (a |=> @(posedge d) b) implies (x |-> @(posedge e) y)) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic bit [9:0] trace [48] = '{
      10'b0110101001, 10'b0001111100, 10'b0101111101, 10'b0011110001, 10'b0110110010, 10'b0111011111,
      10'b0001101111, 10'b0101111111, 10'b0001110011, 10'b0111111110, 10'b0100000000, 10'b0001000110,
      10'b0011111111, 10'b0001111100, 10'b0011111010, 10'b0011011100, 10'b0101111011, 10'b0111001110,
      10'b0011101100, 10'b0001100010, 10'b0011111111, 10'b0100011001, 10'b0111010101, 10'b0110110010,
      10'b0101001111, 10'b0101000001, 10'b0100100110, 10'b0111011011, 10'b0100000011, 10'b0111000100,
      10'b0100000101, 10'b0001010010, 10'b0010011100, 10'b0011110010, 10'b0110110110, 10'b0010110011,
      10'b0011101110, 10'b0100011001, 10'b0110000001, 10'b0100011010, 10'b0100010100, 10'b0111111101,
      10'b0110111100, 10'b0110101001, 10'b0010101101, 10'b0010111101, 10'b0100000100, 10'b0111010111};
    {a, b, x, y, n} = trace[0][5:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][9]; gate = trace[i][7];
      if (i + 1 < $size(trace)) {a, b, x, y, n} <= trace[i + 1][5:0];
      d <= gate; c = trace[i][8]; any = 1; #0 e = trace[i][6];
      #5 {c, d, e, any} = 0;
    end
  end
endmodule
