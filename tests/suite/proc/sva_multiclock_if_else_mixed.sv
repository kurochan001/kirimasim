/*
:name: sva_multiclock_if_else_mixed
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
:expected_stdout: @sva_multiclock_if_else_mixed.expected
*/
module top;
  bit c, d, e, a, b, x, y, r, any, gate;
  bit [1:0] n;
  int t;
  assert property (@(posedge c) if (a) @(posedge d) b else @(posedge e) x) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic bit [9:0] trace [48] = '{
      10'b0111111001, 10'b0111011010, 10'b0111001100, 10'b0010101011, 10'b0010000000, 10'b0010101111,
      10'b0011110110, 10'b0110111100, 10'b0001000110, 10'b0110110100, 10'b0011101100, 10'b0011111101,
      10'b0010101101, 10'b0101011101, 10'b0011110101, 10'b0011101001, 10'b0110100000, 10'b0101111111,
      10'b0101011110, 10'b0011111100, 10'b0010110101, 10'b0011101101, 10'b0010101101, 10'b0010011000,
      10'b0101010111, 10'b0001110000, 10'b0010011101, 10'b0110011000, 10'b0101110010, 10'b0110111100,
      10'b0110011101, 10'b0001111110, 10'b0011011100, 10'b0110101000, 10'b0101011111, 10'b0001111111,
      10'b0011011101, 10'b0001111110, 10'b0010010011, 10'b0100100011, 10'b0111100000, 10'b0010001011,
      10'b0001100110, 10'b0010010101, 10'b0100001000, 10'b0101011001, 10'b0101011101, 10'b0110011001};
    {a, b, x, y, n} = trace[0][5:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][9]; gate = trace[i][7];
      if (i + 1 < $size(trace)) {a, b, x, y, n} <= trace[i + 1][5:0];
      d <= gate; c = trace[i][8]; any = 1; #0 e = trace[i][6];
      #5 {c, d, e, any} = 0;
    end
  end
endmodule
