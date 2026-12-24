/*
:name: sva_multiclock_clockvar_mixed
:description: operands that clocking blocks sample, against the Annex F oracle
:tags: proc assert
:type: simulation
:lrm: 1800-2023 16.10 16.13 16.16.1 F.5.1
:oracle: spec
:spec_check: ai
:fourstate: no
:nondeterministic: no
:generator: gen_sva_multiclock_matrix.py@1
:top_module: top
:expected_stdout: @sva_multiclock_clockvar_mixed.expected
*/
module top;
  bit c, d, e, a, b, x, y, r, any, gate;
  bit [1:0] n;
  int t;
  clocking cb @(posedge d); input b; endclocking
  clocking cc @(posedge c); input a, x; endclocking
  assert property (@(posedge c) cc.a ##1 @(posedge d) cb.b |=> @(cc) cc.x) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic bit [9:0] trace [48] = '{
      10'b0111001010, 10'b0010101010, 10'b0111001011, 10'b0011010101, 10'b0011011111, 10'b0100111111,
      10'b0001110111, 10'b0010100011, 10'b0010010011, 10'b0110101100, 10'b0101000011, 10'b0001101010,
      10'b0100111010, 10'b0010001101, 10'b0010111101, 10'b0100101101, 10'b0001100001, 10'b0110001001,
      10'b0110011001, 10'b0010111100, 10'b0010101011, 10'b0100010111, 10'b0010101101, 10'b0110010010,
      10'b0110100101, 10'b0100101110, 10'b0100111100, 10'b0010111110, 10'b0101101010, 10'b0011111101,
      10'b0101110111, 10'b0101110001, 10'b0110000001, 10'b0010100110, 10'b0100110111, 10'b0111001000,
      10'b0101110101, 10'b0101010111, 10'b0010111001, 10'b0011011010, 10'b0011110000, 10'b0110011110,
      10'b0111101111, 10'b0101101010, 10'b0110111100, 10'b0101111010, 10'b0100010111, 10'b0110111110};
    {a, b, x, y, n} = trace[0][5:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][9]; gate = trace[i][7];
      if (i + 1 < $size(trace)) {a, b, x, y, n} <= trace[i + 1][5:0];
      d <= gate; c = trace[i][8]; any = 1; #0 e = trace[i][6];
      #5 {c, d, e, any} = 0;
    end
  end
endmodule
