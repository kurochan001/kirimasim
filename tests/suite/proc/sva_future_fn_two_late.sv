/*
:name: sva_future_fn_two_late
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
:expected_stdout: @sva_future_fn_two_late.expected
*/
module top;
  bit g, c, d, b, r;
  logic a;
  logic [1:0] v;
  int t;
  global clocking @(posedge g); endclocking
  assert property (@(posedge c) b |-> $future_gclk(a) !== a || $steady_gclk(v)) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic logic [7:0] trace [56] = '{
      8'b01000000, 8'b000110z0, 8'b01110000, 8'b01001000, 8'b01010010, 8'b01111001, 8'b00110010,
      8'b0000111x, 8'b01111111, 8'b00011000, 8'b00100100, 8'b01001101, 8'b01001011, 8'b01111000,
      8'b01011101, 8'b00001zx1, 8'b001110x0, 8'b00101110, 8'b010000x1, 8'b00001110, 8'b001111z0,
      8'b00101011, 8'b00001zzz, 8'b00011101, 8'b01011111, 8'b01011101, 8'b0011011z, 8'b00101111,
      8'b001001z1, 8'b00000111, 8'b0111010x, 8'b011111x0, 8'b00001xz1, 8'b000101z1, 8'b00010x00,
      8'b00001000, 8'b01010010, 8'b00010101, 8'b01111011, 8'b01011110, 8'b01011101, 8'b00111011,
      8'b001100z1, 8'b0110100x, 8'b000011x1, 8'b01101101, 8'b01111011, 8'b00000010, 8'b011001x1,
      8'b001010z0, 8'b01100000, 8'b01100011, 8'b00011001, 8'b00011011, 8'b00101111, 8'b00111z11};
    {b, a, v} = trace[0][3:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][7];
      if (i + 1 < $size(trace)) {b, a, v} <= trace[i + 1][3:0];
      g = trace[i][6]; c <= trace[i][5]; #0 d = trace[i][4];
      #5 {g, c, d} = 0;
    end
  end
endmodule
