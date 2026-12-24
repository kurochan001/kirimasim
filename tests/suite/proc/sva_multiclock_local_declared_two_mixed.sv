/*
:name: sva_multiclock_local_declared_two_mixed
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
:expected_stdout: @sva_multiclock_local_declared_two_mixed.expected
*/
module top;
  bit c, d, e, a, b, x, y, r, any, gate;
  bit [1:0] n;
  int t;
  property q; int v = n; (@(posedge d) b ##1 n != v) and (@(posedge e) x ##1 n >= v); endproperty
  assert property (@(posedge c) a |=> q) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic bit [9:0] trace [48] = '{
      10'b0001010111, 10'b0111000111, 10'b0010010100, 10'b0100101001, 10'b0001101100, 10'b0111011100,
      10'b0001111011, 10'b0001111101, 10'b0101011100, 10'b0110011000, 10'b0010101011, 10'b0010011111,
      10'b0011110110, 10'b0110101000, 10'b0111010001, 10'b0111000111, 10'b0111101101, 10'b0101101001,
      10'b0010101100, 10'b0001110100, 10'b0101100010, 10'b0101111001, 10'b0011010110, 10'b0011111100,
      10'b0010010110, 10'b0110111101, 10'b0110001000, 10'b0110100000, 10'b0100010100, 10'b0101111000,
      10'b0111100110, 10'b0111110100, 10'b0101110110, 10'b0100011110, 10'b0111101100, 10'b0001011101,
      10'b0100101100, 10'b0010001110, 10'b0100011010, 10'b0100010011, 10'b0111011101, 10'b0110101000,
      10'b0110111001, 10'b0111110110, 10'b0011111011, 10'b0111110010, 10'b0100011101, 10'b0101000110};
    {a, b, x, y, n} = trace[0][5:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][9]; gate = trace[i][7];
      if (i + 1 < $size(trace)) {a, b, x, y, n} <= trace[i + 1][5:0];
      d <= gate; c = trace[i][8]; any = 1; #0 e = trace[i][6];
      #5 {c, d, e, any} = 0;
    end
  end
endmodule
