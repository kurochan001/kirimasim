/*
:name: sva_multiclock_named_no_flow_out_apart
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
:expected_stdout: @sva_multiclock_named_no_flow_out_apart.expected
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
      10'b0100101110, 10'b0001000000, 10'b0100011101, 10'b0100100011, 10'b0010111011, 10'b0100001000,
      10'b0100011010, 10'b0010010001, 10'b0010111011, 10'b0100101111, 10'b0010111000, 10'b0100001111,
      10'b0100100010, 10'b0010100111, 10'b0100010000, 10'b0010010000, 10'b0100110111, 10'b0010111100,
      10'b0010001101, 10'b0100100110, 10'b0010101100, 10'b0010100101, 10'b0010111111, 10'b0010001010,
      10'b0001001111, 10'b0001100101, 10'b0100011001, 10'b0100111100, 10'b0100010100, 10'b0010111001,
      10'b0100000100, 10'b0010100010, 10'b0001100101, 10'b0001010101, 10'b0100011011, 10'b0010101101,
      10'b0100011110, 10'b0001010111, 10'b0010101110, 10'b0010100001, 10'b0001111010, 10'b0010011110,
      10'b0010110111, 10'b0100101101, 10'b0001100011, 10'b0100111101, 10'b0010111110, 10'b0010101111};
    {a, b, x, y, n} = trace[0][5:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][9]; gate = trace[i][7];
      if (i + 1 < $size(trace)) {a, b, x, y, n} <= trace[i + 1][5:0];
      d <= gate; c = trace[i][8]; any = 1; #0 e = trace[i][6];
      #5 {c, d, e, any} = 0;
    end
  end
endmodule
