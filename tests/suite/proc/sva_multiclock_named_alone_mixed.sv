/*
:name: sva_multiclock_named_alone_mixed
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
:expected_stdout: @sva_multiclock_named_alone_mixed.expected
*/
module top;
  bit c, d, e, a, b, x, y, r, any, gate;
  bit [1:0] n;
  int t;
  sequence sc; @(posedge c) a ##1 b; endsequence
  property pd; @(posedge d) x; endproperty
  assert property (sc |=> pd) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic bit [9:0] trace [48] = '{
      10'b0111011000, 10'b0100110110, 10'b0010100001, 10'b0011111111, 10'b0111111101, 10'b0010010011,
      10'b0011111100, 10'b0101100101, 10'b0100011100, 10'b0101101100, 10'b0111010000, 10'b0010001110,
      10'b0101111011, 10'b0011111010, 10'b0011011101, 10'b0110001111, 10'b0111111100, 10'b0100010100,
      10'b0100000001, 10'b0111010001, 10'b0101000111, 10'b0011111101, 10'b0111110010, 10'b0001111101,
      10'b0001111010, 10'b0100100100, 10'b0101101101, 10'b0101100100, 10'b0001011110, 10'b0010110111,
      10'b0011001010, 10'b0101111110, 10'b0111011001, 10'b0101101111, 10'b0101000010, 10'b0100110010,
      10'b0010110101, 10'b0100101101, 10'b0101011011, 10'b0010110001, 10'b0001000111, 10'b0011011001,
      10'b0111110110, 10'b0100110101, 10'b0101001101, 10'b0101000011, 10'b0111100011, 10'b0001011101};
    {a, b, x, y, n} = trace[0][5:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][9]; gate = trace[i][7];
      if (i + 1 < $size(trace)) {a, b, x, y, n} <= trace[i + 1][5:0];
      d <= gate; c = trace[i][8]; any = 1; #0 e = trace[i][6];
      #5 {c, d, e, any} = 0;
    end
  end
endmodule
