/*
:name: sva_multiclock_flow_paren_mixed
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
:expected_stdout: @sva_multiclock_flow_paren_mixed.expected
*/
module top;
  bit c, d, e, a, b, x, y, r, any, gate;
  bit [1:0] n;
  int t;
  assert property (@(posedge c) (a ##1 @(posedge d) b) |=> x) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic bit [9:0] trace [48] = '{
      10'b0111110010, 10'b0010100010, 10'b0011101100, 10'b0001100110, 10'b0011111110, 10'b0101100111,
      10'b0011111010, 10'b0101010001, 10'b0110110000, 10'b0111101011, 10'b0110011000, 10'b0110111010,
      10'b0001001100, 10'b0100101011, 10'b0011100000, 10'b0001011101, 10'b0010100101, 10'b0010101000,
      10'b0111110001, 10'b0011011001, 10'b0101011011, 10'b0101110110, 10'b0100011000, 10'b0100010100,
      10'b0001001000, 10'b0111101000, 10'b0110100000, 10'b0011101110, 10'b0111000010, 10'b0001010101,
      10'b0011111100, 10'b0111101011, 10'b0001010001, 10'b0011001100, 10'b0110111100, 10'b0111010101,
      10'b0101100010, 10'b0010110111, 10'b0100001101, 10'b0111010100, 10'b0111100011, 10'b0010101111,
      10'b0111100111, 10'b0010010010, 10'b0101111100, 10'b0111000010, 10'b0101101010, 10'b0100011010};
    {a, b, x, y, n} = trace[0][5:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][9]; gate = trace[i][7];
      if (i + 1 < $size(trace)) {a, b, x, y, n} <= trace[i + 1][5:0];
      d <= gate; c = trace[i][8]; any = 1; #0 e = trace[i][6];
      #5 {c, d, e, any} = 0;
    end
  end
endmodule
