/*
:name: sva_abort_later_nexttime_reject
:description: an asynchronous abort in a property, against the Annex F oracle
:tags: proc assert
:type: simulation
:lrm: 1800-2023 16.12.14 F.5.1 F.5.3.1
:oracle: spec
:spec_check: ai
:fourstate: no
:nondeterministic: no
:generator: gen_sva_abort_matrix.py@1
:top_module: top
:expected_stdout: @sva_abort_later_nexttime_reject.expected
*/
module top;
  bit c, d, a, b, x, y, off;
  bit [1:0] n;
  int t;
  assert property (@(posedge c) a |=> nexttime [0] (reject_on (x) b)) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic bit [8:0] trace [72] = '{
      9'b011110010, 9'b000110000, 9'b011101011, 9'b000110000, 9'b000100010, 9'b000100010,
      9'b010000000, 9'b000000011, 9'b000111010, 9'b000111011, 9'b011110000, 9'b000100000,
      9'b010111010, 9'b000100001, 9'b000010010, 9'b000111000, 9'b011001011, 9'b000001001,
      9'b011110010, 9'b000100010, 9'b010110010, 9'b000110000, 9'b000110011, 9'b000100010,
      9'b010000011, 9'b000011011, 9'b011100111, 9'b000110110, 9'b001110000, 9'b000110001,
      9'b011100010, 9'b000000011, 9'b000111010, 9'b000111000, 9'b000111010, 9'b000111010,
      9'b011100011, 9'b000010001, 9'b001110011, 9'b000000100, 9'b001011101, 9'b000110111,
      9'b010010000, 9'b000110001, 9'b000101010, 9'b000010010, 9'b011110100, 9'b000010001,
      9'b001100010, 9'b000110001, 9'b001111000, 9'b000100001, 9'b000111000, 9'b000100010,
      9'b000110000, 9'b000010010, 9'b001101011, 9'b000001011, 9'b011001011, 9'b000110010,
      9'b011010010, 9'b000010011, 9'b011110111, 9'b000110011, 9'b011110001, 9'b000011011,
      9'b010010000, 9'b000010000, 9'b011000011, 9'b000011010, 9'b010000010, 9'b000110100};
    {a, b, x, y, n} = trace[0][5:0];
    foreach (trace[i]) begin
      #1 t = i; off = trace[i][8];
      if (i + 1 < $size(trace)) {a, b, x, y, n} <= trace[i + 1][5:0];
      d <= trace[i][6]; c = trace[i][7];
    end
  end
endmodule
