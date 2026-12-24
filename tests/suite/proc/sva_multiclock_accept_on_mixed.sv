/*
:name: sva_multiclock_accept_on_mixed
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
:expected_stdout: @sva_multiclock_accept_on_mixed.expected
*/
module top;
  bit c, d, e, a, b, x, y, r, any, gate;
  bit [1:0] n;
  int t;
  assert property (@(posedge c) sync_accept_on (x) (a |=> @(posedge d) b ##1 y)) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic bit [9:0] trace [48] = '{
      10'b0111110000, 10'b0111100100, 10'b0110111100, 10'b0111101111, 10'b0001111111, 10'b0010001111,
      10'b0111011111, 10'b0101110110, 10'b0010001000, 10'b0101100111, 10'b0001111101, 10'b0011001101,
      10'b0101011111, 10'b0110110111, 10'b0111001100, 10'b0001001111, 10'b0110001111, 10'b0111011011,
      10'b0001111011, 10'b0011000100, 10'b0101010101, 10'b0110111110, 10'b0101100100, 10'b0110011101,
      10'b0111110110, 10'b0100000001, 10'b0100100011, 10'b0110100100, 10'b0100011111, 10'b0111101010,
      10'b0010110110, 10'b0110110100, 10'b0100010001, 10'b0001100110, 10'b0111010101, 10'b0110001111,
      10'b0100110110, 10'b0010001011, 10'b0011001101, 10'b0100010110, 10'b0011111110, 10'b0011111010,
      10'b0100011111, 10'b0101100111, 10'b0010101000, 10'b0111011100, 10'b0001011000, 10'b0101011100};
    {a, b, x, y, n} = trace[0][5:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][9]; gate = trace[i][7];
      if (i + 1 < $size(trace)) {a, b, x, y, n} <= trace[i + 1][5:0];
      d <= gate; c = trace[i][8]; any = 1; #0 e = trace[i][6];
      #5 {c, d, e, any} = 0;
    end
  end
endmodule
