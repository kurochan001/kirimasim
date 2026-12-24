/*
:name: sva_multiclock_named_no_flow_out_mixed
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
:expected_stdout: @sva_multiclock_named_no_flow_out_mixed.expected
*/
module top;
  bit c, d, e, a, b, x, y, r, any, gate;
  bit [1:0] n;
  int t;
  sequence sd; @(posedge d) b ##1 x; endsequence
  assert property (@(posedge c) a ##1 sd ##1 y) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic bit [9:0] trace [48] = '{
      10'b0010011011, 10'b0111111111, 10'b0001111100, 10'b0010111101, 10'b0010011110, 10'b0010111101,
      10'b0010011001, 10'b0100100000, 10'b0101100111, 10'b0011110100, 10'b0111100011, 10'b0101110101,
      10'b0010111110, 10'b0010000100, 10'b0001011111, 10'b0001011000, 10'b0010111101, 10'b0001000010,
      10'b0001001101, 10'b0010001001, 10'b0111111111, 10'b0100011101, 10'b0101111101, 10'b0100101110,
      10'b0010110110, 10'b0111110011, 10'b0001000000, 10'b0001001101, 10'b0011010011, 10'b0001110110,
      10'b0101111111, 10'b0101100011, 10'b0101010011, 10'b0111001011, 10'b0100100101, 10'b0100100010,
      10'b0010000110, 10'b0110110111, 10'b0011011001, 10'b0101110100, 10'b0001011111, 10'b0011111100,
      10'b0111101011, 10'b0110101011, 10'b0110111001, 10'b0100111010, 10'b0010101111, 10'b0011001110};
    {a, b, x, y, n} = trace[0][5:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][9]; gate = trace[i][7];
      if (i + 1 < $size(trace)) {a, b, x, y, n} <= trace[i + 1][5:0];
      d <= gate; c = trace[i][8]; any = 1; #0 e = trace[i][6];
      #5 {c, d, e, any} = 0;
    end
  end
endmodule
