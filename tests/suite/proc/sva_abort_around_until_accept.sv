/*
:name: sva_abort_around_until_accept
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
:expected_stdout: @sva_abort_around_until_accept.expected
*/
module top;
  bit c, d, a, b, x, y, off;
  bit [1:0] n;
  int t;
  assert property (@(posedge c) accept_on (x) ((a || b) until (a && b && y))) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic bit [8:0] trace [72] = '{
      9'b000110010, 9'b000110010, 9'b011100001, 9'b000110010, 9'b011000011, 9'b000110000,
      9'b010110001, 9'b000110110, 9'b001010001, 9'b000010001, 9'b011100001, 9'b000011001,
      9'b010110011, 9'b000110010, 9'b010110001, 9'b000110111, 9'b000111100, 9'b000000111,
      9'b000100101, 9'b000100011, 9'b011000001, 9'b000110000, 9'b010110001, 9'b000100001,
      9'b011110100, 9'b000000010, 9'b010110011, 9'b000010000, 9'b011000001, 9'b000010001,
      9'b010001000, 9'b000111001, 9'b000001001, 9'b000110111, 9'b001110010, 9'b000101111,
      9'b011011111, 9'b000010111, 9'b011010100, 9'b000000011, 9'b000000001, 9'b000110011,
      9'b011000010, 9'b000000010, 9'b010100010, 9'b000101011, 9'b001101011, 9'b000110000,
      9'b011100000, 9'b000110001, 9'b010010100, 9'b000110010, 9'b001000010, 9'b000010000,
      9'b010110110, 9'b000010001, 9'b000110001, 9'b000110000, 9'b010110000, 9'b000110010,
      9'b011101010, 9'b000000100, 9'b010111001, 9'b000001110, 9'b010111111, 9'b000010111,
      9'b011000101, 9'b000001110, 9'b011111011, 9'b000011111, 9'b010001000, 9'b000011011};
    {a, b, x, y, n} = trace[0][5:0];
    foreach (trace[i]) begin
      #1 t = i; off = trace[i][8];
      if (i + 1 < $size(trace)) {a, b, x, y, n} <= trace[i + 1][5:0];
      d <= trace[i][6]; c = trace[i][7];
    end
  end
endmodule
