/*
:name: sva_multiclock_overlap_mixed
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
:expected_stdout: @sva_multiclock_overlap_mixed.expected
*/
module top;
  bit c, d, e, a, b, x, y, r, any, gate;
  bit [1:0] n;
  int t;
  assert property (@(posedge c) a |-> @(posedge d) b) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic bit [9:0] trace [48] = '{
      10'b0110100010, 10'b0111100101, 10'b0010000100, 10'b0111011000, 10'b0001101010, 10'b0010101010,
      10'b0001101101, 10'b0001100001, 10'b0010101111, 10'b0100101111, 10'b0111010110, 10'b0010011000,
      10'b0100000011, 10'b0010000101, 10'b0010101001, 10'b0101101100, 10'b0010100001, 10'b0100011001,
      10'b0011000010, 10'b0101101001, 10'b0011101001, 10'b0001000101, 10'b0101110100, 10'b0100111010,
      10'b0110011110, 10'b0100110010, 10'b0010110001, 10'b0001010101, 10'b0111110111, 10'b0110100000,
      10'b0001110010, 10'b0100110111, 10'b0111110101, 10'b0111010010, 10'b0111001000, 10'b0010110101,
      10'b0111100111, 10'b0001111001, 10'b0100110001, 10'b0100101100, 10'b0111011111, 10'b0100110101,
      10'b0100001011, 10'b0100010110, 10'b0111010101, 10'b0010101100, 10'b0111110101, 10'b0001111100};
    {a, b, x, y, n} = trace[0][5:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][9]; gate = trace[i][7];
      if (i + 1 < $size(trace)) {a, b, x, y, n} <= trace[i + 1][5:0];
      d <= gate; c = trace[i][8]; any = 1; #0 e = trace[i][6];
      #5 {c, d, e, any} = 0;
    end
  end
endmodule
