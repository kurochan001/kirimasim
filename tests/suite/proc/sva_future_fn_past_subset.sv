/*
:name: sva_future_fn_past_subset
:description: a function of the next global tick, against the Annex F oracle
:tags: proc assert
:type: simulation
:lrm: 1800-2023 14.14 16.9.4 F.5
:oracle: spec
:spec_check: ai
:fourstate: yes
:nondeterministic: no
:generator: gen_sva_future_matrix.py@1
:top_module: top
:expected_stdout: @sva_future_fn_past_subset.expected
*/
module top;
  bit g, c, d, b, r;
  logic a;
  logic [1:0] v;
  int t;
  global clocking @(posedge g); endclocking
  assert property (@(posedge c) b |-> $past(a) === $future_gclk(a)) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic logic [7:0] trace [56] = '{
      8'b00000011, 8'b01001x1x, 8'b01101000, 8'b01110111, 8'b0110111z, 8'b01101100, 8'b01111100,
      8'b01011010, 8'b011111x0, 8'b01011100, 8'b00000z00, 8'b01101100, 8'b0000110z, 8'b01111001,
      8'b0100101x, 8'b00011001, 8'b00000z01, 8'b01101100, 8'b01011010, 8'b01011011, 8'b01101011,
      8'b00011001, 8'b01100100, 8'b00011000, 8'b0000000x, 8'b00011101, 8'b01101110, 8'b010111x1,
      8'b01101111, 8'b00001111, 8'b01011001, 8'b0000111z, 8'b010010z0, 8'b01000x01, 8'b01111011,
      8'b01111x1x, 8'b00011100, 8'b00001001, 8'b010111z1, 8'b000110x1, 8'b0000111z, 8'b01111x0z,
      8'b00001110, 8'b00000110, 8'b00000010, 8'b00011111, 8'b01111x10, 8'b0111110x, 8'b011010x0,
      8'b00011z11, 8'b01100011, 8'b01111001, 8'b0101000z, 8'b00011001, 8'b00001110, 8'b00001x00};
    {b, a, v} = trace[0][3:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][7];
      if (i + 1 < $size(trace)) {b, a, v} <= trace[i + 1][3:0];
      g = trace[i][6]; c = trace[i][5]; #0 d = trace[i][4];
      #5 {g, c, d} = 0;
    end
  end
endmodule
