/*
:name: sva_multiclock_disable_nonoverlap_apart
:description: a disable condition of a property on several clocks, against the Annex F oracle
:tags: proc assert
:type: simulation
:lrm: 1800-2023 16.10 16.13 16.16.1 F.5.1
:oracle: spec
:spec_check: ai
:fourstate: no
:nondeterministic: no
:generator: gen_sva_multiclock_matrix.py@1
:top_module: top
:expected_stdout: @sva_multiclock_disable_nonoverlap_apart.expected
*/
module top;
  bit c, d, e, a, b, x, y, r, any, gate;
  bit [1:0] n;
  int t;
  assert property (@(posedge c) disable iff (r) a |=> @(posedge d) b) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic bit [9:0] trace [48] = '{
      10'b0010011101, 10'b0010001100, 10'b0010101100, 10'b0100101110, 10'b0100111110, 10'b0001100011,
      10'b0010111100, 10'b1001001000, 10'b0010101100, 10'b0010011111, 10'b1100010110, 10'b1100111000,
      10'b0010010101, 10'b0010110111, 10'b0100110110, 10'b0010001101, 10'b0001011111, 10'b0001111110,
      10'b0010110111, 10'b0001110010, 10'b0010100110, 10'b0010010001, 10'b0001101101, 10'b0100001110,
      10'b0010000110, 10'b0001101000, 10'b0001100101, 10'b0100000100, 10'b0001000010, 10'b0010011110,
      10'b0010010011, 10'b0100110110, 10'b1010110011, 10'b0010010100, 10'b0010111011, 10'b0010010101,
      10'b0100011010, 10'b0001011101, 10'b0010100111, 10'b0010011101, 10'b0010010010, 10'b0010111100,
      10'b0010001010, 10'b0100110011, 10'b0010100001, 10'b0001100101, 10'b0001000010, 10'b0100001000};
    {a, b, x, y, n} = trace[0][5:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][9]; gate = trace[i][7];
      if (i + 1 < $size(trace)) {a, b, x, y, n} <= trace[i + 1][5:0];
      d <= gate; c = trace[i][8]; any = 1; #0 e = trace[i][6];
      #5 {c, d, e, any} = 0;
    end
  end
endmodule
