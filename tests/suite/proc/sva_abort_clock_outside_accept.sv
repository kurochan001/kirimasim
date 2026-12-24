/*
:name: sva_abort_clock_outside_accept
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
:expected_stdout: @sva_abort_clock_outside_accept.expected
*/
module top;
  bit c, d, a, b, x, y, off;
  bit [1:0] n;
  int t;
  assert property (@(posedge c) a |=> @(posedge d) accept_on (x) (b ##1 @(posedge c) a)) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic bit [8:0] trace [72] = '{
      9'b010100001, 9'b000111001, 9'b010101100, 9'b000111010, 9'b010011000, 9'b000011000,
      9'b000100000, 9'b000100101, 9'b011100111, 9'b000111100, 9'b011111111, 9'b000011111,
      9'b011101111, 9'b000110010, 9'b010010001, 9'b000110010, 9'b010110001, 9'b000110011,
      9'b000010001, 9'b000010011, 9'b010000100, 9'b000110011, 9'b010010011, 9'b000000011,
      9'b010100001, 9'b000110011, 9'b011000011, 9'b000110010, 9'b000010011, 9'b000011110,
      9'b010110000, 9'b000110110, 9'b011001011, 9'b000111010, 9'b010101111, 9'b000011100,
      9'b011100010, 9'b000110000, 9'b010110011, 9'b000110110, 9'b010010110, 9'b000110010,
      9'b011100000, 9'b000110011, 9'b000110011, 9'b000110000, 9'b011000000, 9'b000101011,
      9'b011110010, 9'b000100010, 9'b011110011, 9'b000100000, 9'b010110001, 9'b000100001,
      9'b010110000, 9'b000110001, 9'b010010100, 9'b000000101, 9'b011010011, 9'b000111010,
      9'b011010000, 9'b000110110, 9'b010110010, 9'b000010000, 9'b000110010, 9'b000110010,
      9'b011100011, 9'b000110010, 9'b011110001, 9'b000100010, 9'b011111001, 9'b000110011};
    {a, b, x, y, n} = trace[0][5:0];
    foreach (trace[i]) begin
      #1 t = i; off = trace[i][8];
      if (i + 1 < $size(trace)) {a, b, x, y, n} <= trace[i + 1][5:0];
      d <= trace[i][6]; c = trace[i][7];
    end
  end
endmodule
