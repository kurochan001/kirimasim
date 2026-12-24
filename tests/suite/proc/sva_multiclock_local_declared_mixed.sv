/*
:name: sva_multiclock_local_declared_mixed
:description: local variables on several clocks, against the Annex F oracle
:tags: proc assert
:type: simulation
:lrm: 1800-2023 16.10 16.13 16.16.1 F.5.1
:oracle: spec
:spec_check: ai
:fourstate: no
:nondeterministic: no
:generator: gen_sva_multiclock_matrix.py@1
:top_module: top
:expected_stdout: @sva_multiclock_local_declared_mixed.expected
*/
module top;
  bit c, d, e, a, b, x, y, r, any, gate;
  bit [1:0] n;
  int t;
  property q; int v = n; @(posedge d) b |=> @(posedge c) (n != v); endproperty
  assert property (@(posedge c) a |=> q) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic bit [9:0] trace [48] = '{
      10'b0100101101, 10'b0001100111, 10'b0101100010, 10'b0001011000, 10'b0001110100, 10'b0001111111,
      10'b0011100010, 10'b0110001011, 10'b0111011000, 10'b0001110101, 10'b0111101010, 10'b0110111000,
      10'b0001111000, 10'b0101011000, 10'b0101111001, 10'b0011000111, 10'b0001010001, 10'b0001101001,
      10'b0011101101, 10'b0011111010, 10'b0100011010, 10'b0100100111, 10'b0100010111, 10'b0010011001,
      10'b0001101111, 10'b0111110011, 10'b0101110000, 10'b0011101100, 10'b0101111101, 10'b0101101100,
      10'b0111101000, 10'b0011101100, 10'b0010111111, 10'b0111100111, 10'b0001110101, 10'b0110010010,
      10'b0101101011, 10'b0110000010, 10'b0111001011, 10'b0111011011, 10'b0101110100, 10'b0010011010,
      10'b0111101110, 10'b0010010101, 10'b0100011010, 10'b0111100010, 10'b0101111000, 10'b0101011111};
    {a, b, x, y, n} = trace[0][5:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][9]; gate = trace[i][7];
      if (i + 1 < $size(trace)) {a, b, x, y, n} <= trace[i + 1][5:0];
      d <= gate; c = trace[i][8]; any = 1; #0 e = trace[i][6];
      #5 {c, d, e, any} = 0;
    end
  end
endmodule
