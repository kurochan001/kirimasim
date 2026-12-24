/*
:name: sva_multiclock_always_mixed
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
:expected_stdout: @sva_multiclock_always_mixed.expected
*/
module top;
  bit c, d, e, a, b, x, y, r, any, gate;
  bit [1:0] n;
  int t;
  assert property (@(posedge c) always (a |-> @(posedge d) (b || x))) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic bit [9:0] trace [48] = '{
      10'b0100000100, 10'b0001000001, 10'b0100111000, 10'b0010110101, 10'b0011010010, 10'b0111010011,
      10'b0111100100, 10'b0010010100, 10'b0001011000, 10'b0001011111, 10'b0011001101, 10'b0001011001,
      10'b0001110100, 10'b0111001010, 10'b0010010011, 10'b0101001111, 10'b0110110111, 10'b0001000111,
      10'b0011110110, 10'b0001010110, 10'b0101011111, 10'b0011111000, 10'b0111110001, 10'b0010100111,
      10'b0110111000, 10'b0011101011, 10'b0100110011, 10'b0111011111, 10'b0001001101, 10'b0101011010,
      10'b0001111111, 10'b0010110000, 10'b0011010000, 10'b0100101100, 10'b0100001111, 10'b0011101101,
      10'b0011010101, 10'b0111010110, 10'b0110111000, 10'b0110110101, 10'b0100010010, 10'b0100101110,
      10'b0110100110, 10'b0100000101, 10'b0011011001, 10'b0010001000, 10'b0010001000, 10'b0001110100};
    {a, b, x, y, n} = trace[0][5:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][9]; gate = trace[i][7];
      if (i + 1 < $size(trace)) {a, b, x, y, n} <= trace[i + 1][5:0];
      d <= gate; c = trace[i][8]; any = 1; #0 e = trace[i][6];
      #5 {c, d, e, any} = 0;
    end
  end
endmodule
