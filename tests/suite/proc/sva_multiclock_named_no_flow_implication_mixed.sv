/*
:name: sva_multiclock_named_no_flow_implication_mixed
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
:expected_stdout: @sva_multiclock_named_no_flow_implication_mixed.expected
*/
module top;
  bit c, d, e, a, b, x, y, r, any, gate;
  bit [1:0] n;
  int t;
  sequence m; a ##1 @(posedge d) b; endsequence
  assert property (@(posedge c) m |=> x) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic bit [9:0] trace [48] = '{
      10'b0001101011, 10'b0100110011, 10'b0010110110, 10'b0100101100, 10'b0111011110, 10'b0101010011,
      10'b0001100010, 10'b0011010101, 10'b0111110110, 10'b0001001101, 10'b0001101101, 10'b0011000010,
      10'b0010101010, 10'b0010111011, 10'b0010011001, 10'b0011011111, 10'b0001011110, 10'b0010011111,
      10'b0001111100, 10'b0101001110, 10'b0110111101, 10'b0110001110, 10'b0110111001, 10'b0101001101,
      10'b0101001110, 10'b0010111100, 10'b0111011100, 10'b0010111100, 10'b0101101110, 10'b0101111100,
      10'b0001011011, 10'b0001011000, 10'b0010010010, 10'b0110111000, 10'b0101110111, 10'b0110011010,
      10'b0110101000, 10'b0111111110, 10'b0100011010, 10'b0101001111, 10'b0010101010, 10'b0001011101,
      10'b0010011000, 10'b0011000000, 10'b0001011100, 10'b0001110101, 10'b0001011100, 10'b0100000010};
    {a, b, x, y, n} = trace[0][5:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][9]; gate = trace[i][7];
      if (i + 1 < $size(trace)) {a, b, x, y, n} <= trace[i + 1][5:0];
      d <= gate; c = trace[i][8]; any = 1; #0 e = trace[i][6];
      #5 {c, d, e, any} = 0;
    end
  end
endmodule
