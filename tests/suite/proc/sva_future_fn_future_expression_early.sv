/*
:name: sva_future_fn_future_expression_early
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
:expected_stdout: @sva_future_fn_future_expression_early.expected
*/
module top;
  bit g, c, d, b, r;
  logic a;
  logic [1:0] v;
  int t;
  global clocking @(posedge g); endclocking
  assert property (@(posedge c) b |-> $future_gclk(a ^ b)) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic logic [7:0] trace [56] = '{
      8'b00100100, 8'b00101010, 8'b00011100, 8'b0011001x, 8'b00001z11, 8'b001111x1, 8'b01001x11,
      8'b01111011, 8'b00001100, 8'b00001110, 8'b00101100, 8'b00111x11, 8'b01110110, 8'b00011111,
      8'b01001010, 8'b0110010x, 8'b01111011, 8'b0101100x, 8'b00110000, 8'b011011z0, 8'b001000x0,
      8'b00000x01, 8'b00011000, 8'b01001001, 8'b00111011, 8'b01001110, 8'b000110z0, 8'b01001000,
      8'b00111001, 8'b00111000, 8'b011010x1, 8'b00001100, 8'b0100010z, 8'b00110100, 8'b00011101,
      8'b01010011, 8'b0011111z, 8'b01001010, 8'b00001101, 8'b01110010, 8'b01101001, 8'b010011z0,
      8'b01001111, 8'b00001011, 8'b01101000, 8'b011110zx, 8'b01011zz0, 8'b01011001, 8'b01010011,
      8'b01100110, 8'b01101010, 8'b01111100, 8'b00011111, 8'b00001001, 8'b0010111z, 8'b001010x1};
    {b, a, v} = trace[0][3:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][7];
      if (i + 1 < $size(trace)) {b, a, v} <= trace[i + 1][3:0];
      c = trace[i][5]; g <= trace[i][6]; #0 d = trace[i][4];
      #5 {g, c, d} = 0;
    end
  end
endmodule
