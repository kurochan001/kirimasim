/*
:name: sva_abort_clock_outside_reject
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
:expected_stdout: @sva_abort_clock_outside_reject.expected
*/
module top;
  bit c, d, a, b, x, y, off;
  bit [1:0] n;
  int t;
  assert property (@(posedge c) a |=> @(posedge d) reject_on (x) (b ##1 @(posedge c) a)) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic bit [8:0] trace [72] = '{
      9'b001000000, 9'b000001111, 9'b010010001, 9'b000100100, 9'b001110110, 9'b000100011,
      9'b010100000, 9'b000000100, 9'b011100110, 9'b000100001, 9'b010100001, 9'b000100101,
      9'b011100010, 9'b000100010, 9'b011100111, 9'b000110101, 9'b010111000, 9'b000010001,
      9'b010010011, 9'b000110000, 9'b010010111, 9'b000110011, 9'b001010010, 9'b000110110,
      9'b010010010, 9'b000110010, 9'b010010000, 9'b000111000, 9'b011111011, 9'b000010010,
      9'b010010011, 9'b000110000, 9'b011000010, 9'b000011000, 9'b010010001, 9'b000000000,
      9'b001000000, 9'b000100000, 9'b011110011, 9'b000110011, 9'b011110000, 9'b000110010,
      9'b011011000, 9'b000110000, 9'b011110110, 9'b000110000, 9'b011100010, 9'b000100100,
      9'b010010111, 9'b000000101, 9'b011010011, 9'b000010001, 9'b010100001, 9'b000010001,
      9'b001100110, 9'b000100001, 9'b001010011, 9'b000110001, 9'b011110000, 9'b000110001,
      9'b011110011, 9'b000001000, 9'b010100011, 9'b000110010, 9'b010110110, 9'b000110001,
      9'b010111000, 9'b000110010, 9'b010010011, 9'b000110110, 9'b000110111, 9'b000110100};
    {a, b, x, y, n} = trace[0][5:0];
    foreach (trace[i]) begin
      #1 t = i; off = trace[i][8];
      if (i + 1 < $size(trace)) {a, b, x, y, n} <= trace[i + 1][5:0];
      d <= trace[i][6]; c = trace[i][7];
    end
  end
endmodule
