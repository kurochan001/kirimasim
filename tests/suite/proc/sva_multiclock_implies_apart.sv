/*
:name: sva_multiclock_implies_apart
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
:expected_stdout: @sva_multiclock_implies_apart.expected
*/
module top;
  bit c, d, e, a, b, x, y, r, any, gate;
  bit [1:0] n;
  int t;
  assert property (@(posedge c) (a |=> @(posedge d) b) implies (x |-> @(posedge e) y)) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic bit [9:0] trace [48] = '{
      10'b0100011010, 10'b0001111010, 10'b0100100001, 10'b0010101001, 10'b0001111110, 10'b0001110100,
      10'b0100011110, 10'b0100011111, 10'b0010100100, 10'b0001000101, 10'b0100101001, 10'b0100111010,
      10'b0100110100, 10'b0100001110, 10'b0100111100, 10'b0001011110, 10'b0010011010, 10'b0010000110,
      10'b0010010001, 10'b0100001101, 10'b0010101101, 10'b0010111100, 10'b0001000010, 10'b0010010011,
      10'b0010101100, 10'b0100010111, 10'b0001001100, 10'b0100111101, 10'b0100001110, 10'b0010011101,
      10'b0001001010, 10'b0100101110, 10'b0001001010, 10'b0100001001, 10'b0100111111, 10'b0010100001,
      10'b0001110011, 10'b0010001010, 10'b0001111001, 10'b0100010001, 10'b0001101010, 10'b0100111101,
      10'b0010111010, 10'b0100011110, 10'b0010111100, 10'b0001011110, 10'b0001011110, 10'b0001101100};
    {a, b, x, y, n} = trace[0][5:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][9]; gate = trace[i][7];
      if (i + 1 < $size(trace)) {a, b, x, y, n} <= trace[i + 1][5:0];
      d <= gate; c = trace[i][8]; any = 1; #0 e = trace[i][6];
      #5 {c, d, e, any} = 0;
    end
  end
endmodule
