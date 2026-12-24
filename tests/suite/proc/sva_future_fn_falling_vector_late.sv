/*
:name: sva_future_fn_falling_vector_late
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
:expected_stdout: @sva_future_fn_falling_vector_late.expected
*/
module top;
  bit g, c, d, b, r;
  logic a;
  logic [1:0] v;
  int t;
  global clocking @(posedge g); endclocking
  assert property (@(posedge c) b |-> $falling_gclk(v)) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic logic [7:0] trace [56] = '{
      8'b01001z00, 8'b000001xx, 8'b00111011, 8'b00111101, 8'b00011x11, 8'b00010x11, 8'b01100001,
      8'b00011110, 8'b0011110z, 8'b01101zx1, 8'b01001x11, 8'b01111110, 8'b011010x1, 8'b01000110,
      8'b00101001, 8'b01011010, 8'b01100000, 8'b00111100, 8'b0110001x, 8'b00110z00, 8'b010011z0,
      8'b0010001x, 8'b01101101, 8'b010100z0, 8'b00011x00, 8'b00111101, 8'b00111010, 8'b00111x11,
      8'b000110x0, 8'b0111001z, 8'b01010x10, 8'b00110110, 8'b01100x10, 8'b0011111x, 8'b001000x1,
      8'b010010z1, 8'b01011001, 8'b01111111, 8'b01001z11, 8'b01001000, 8'b011010z1, 8'b01110010,
      8'b01101101, 8'b00111101, 8'b0110101x, 8'b0111111x, 8'b001101x1, 8'b01111101, 8'b010111zx,
      8'b00011011, 8'b01111110, 8'b0011011z, 8'b01101101, 8'b0001111x, 8'b00111x10, 8'b00101111};
    {b, a, v} = trace[0][3:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][7];
      if (i + 1 < $size(trace)) {b, a, v} <= trace[i + 1][3:0];
      g = trace[i][6]; c <= trace[i][5]; #0 d = trace[i][4];
      #5 {g, c, d} = 0;
    end
  end
endmodule
