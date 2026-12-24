/*
:name: sva_multiclock_reject_on_apart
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
:expected_stdout: @sva_multiclock_reject_on_apart.expected
*/
module top;
  bit c, d, e, a, b, x, y, r, any, gate;
  bit [1:0] n;
  int t;
  assert property (@(posedge c) a |=> @(posedge d) sync_reject_on (x) (b ##1 1 ##1 @(posedge e) y)) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic bit [9:0] trace [48] = '{
      10'b0010111101, 10'b0001001111, 10'b0010110000, 10'b0100010100, 10'b0001111100, 10'b0010010101,
      10'b0010001000, 10'b0010110110, 10'b0010111001, 10'b0100111010, 10'b0100000000, 10'b0010010111,
      10'b0100111001, 10'b0100111101, 10'b0100100100, 10'b0100010110, 10'b0001001011, 10'b0010001000,
      10'b0010100110, 10'b0010001111, 10'b0100100011, 10'b0010111110, 10'b0100011011, 10'b0100101111,
      10'b0001111101, 10'b0001111111, 10'b0001110001, 10'b0010101110, 10'b0010111100, 10'b0100101100,
      10'b0010011101, 10'b0100111001, 10'b0100010100, 10'b0010111100, 10'b0010101000, 10'b0100001010,
      10'b0010111111, 10'b0100111110, 10'b0010011110, 10'b0100011101, 10'b0100100001, 10'b0010111000,
      10'b0100010001, 10'b0001110011, 10'b0100001011, 10'b0001111101, 10'b0001001100, 10'b0100010010};
    {a, b, x, y, n} = trace[0][5:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][9]; gate = trace[i][7];
      if (i + 1 < $size(trace)) {a, b, x, y, n} <= trace[i + 1][5:0];
      d <= gate; c = trace[i][8]; any = 1; #0 e = trace[i][6];
      #5 {c, d, e, any} = 0;
    end
  end
endmodule
