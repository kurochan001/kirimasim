/*
:name: sva_multiclock_override_mixed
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
:expected_stdout: @sva_multiclock_override_mixed.expected
*/
module top;
  bit c, d, e, a, b, x, y, r, any, gate;
  bit [1:0] n;
  int t;
  assert property (@(posedge e) @(posedge c) a ##1 @(posedge d) b) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic bit [9:0] trace [48] = '{
      10'b0100101011, 10'b0011111100, 10'b0010000110, 10'b0010101000, 10'b0111111101, 10'b0110111101,
      10'b0001100010, 10'b0111011001, 10'b0010010001, 10'b0100111111, 10'b0101110111, 10'b0111111111,
      10'b0100111011, 10'b0011100111, 10'b0001010010, 10'b0111000110, 10'b0010001010, 10'b0010100101,
      10'b0100110111, 10'b0110110101, 10'b0100101111, 10'b0001000111, 10'b0100001110, 10'b0011111000,
      10'b0001011110, 10'b0100111010, 10'b0100000001, 10'b0100000111, 10'b0101111011, 10'b0101100011,
      10'b0010110111, 10'b0111110100, 10'b0110011100, 10'b0001111000, 10'b0111111101, 10'b0010101010,
      10'b0100111111, 10'b0011001000, 10'b0110010101, 10'b0111011000, 10'b0111101111, 10'b0011110011,
      10'b0011001000, 10'b0001111011, 10'b0001110100, 10'b0001011110, 10'b0100001001, 10'b0111011110};
    {a, b, x, y, n} = trace[0][5:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][9]; gate = trace[i][7];
      if (i + 1 < $size(trace)) {a, b, x, y, n} <= trace[i + 1][5:0];
      d <= gate; c = trace[i][8]; any = 1; #0 e = trace[i][6];
      #5 {c, d, e, any} = 0;
    end
  end
endmodule
