/*
:name: sva_multiclock_named_no_flow_implication_apart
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
:expected_stdout: @sva_multiclock_named_no_flow_implication_apart.expected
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
      10'b0010111110, 10'b0100101100, 10'b0001011101, 10'b0100111011, 10'b0010111111, 10'b0001111110,
      10'b0001101010, 10'b0100111010, 10'b0010010011, 10'b0100011000, 10'b0010110111, 10'b0001111111,
      10'b0001110100, 10'b0100110001, 10'b0100101011, 10'b0010101111, 10'b0010001111, 10'b0100111110,
      10'b0100101111, 10'b0010111011, 10'b0100101011, 10'b0100011001, 10'b0100111111, 10'b0010001100,
      10'b0100010101, 10'b0001111101, 10'b0100111101, 10'b0010111111, 10'b0100001001, 10'b0010111110,
      10'b0010010110, 10'b0100110100, 10'b0100111011, 10'b0001010101, 10'b0100101110, 10'b0100010111,
      10'b0010100110, 10'b0010010000, 10'b0001101010, 10'b0010101000, 10'b0010011100, 10'b0010100010,
      10'b0010011111, 10'b0100100001, 10'b0010101100, 10'b0010111001, 10'b0010010111, 10'b0010011000};
    {a, b, x, y, n} = trace[0][5:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][9]; gate = trace[i][7];
      if (i + 1 < $size(trace)) {a, b, x, y, n} <= trace[i + 1][5:0];
      d <= gate; c = trace[i][8]; any = 1; #0 e = trace[i][6];
      #5 {c, d, e, any} = 0;
    end
  end
endmodule
