/*
:name: sva_future_fn_future_select_late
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
:expected_stdout: @sva_future_fn_future_select_late.expected
*/
module top;
  bit g, c, d, b, r;
  logic a;
  logic [1:0] v;
  int t;
  global clocking @(posedge g); endclocking
  assert property (@(posedge c) b |-> $future_gclk(v[1]) == v[0]) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic logic [7:0] trace [56] = '{
      8'b011000zz, 8'b01000010, 8'b011100x1, 8'b0011011x, 8'b01111z1z, 8'b00110001, 8'b01111001,
      8'b01011011, 8'b0001100z, 8'b011101z1, 8'b00110x11, 8'b01011010, 8'b00001z01, 8'b0100110x,
      8'b000011x1, 8'b00101xz0, 8'b01101011, 8'b01101101, 8'b01001111, 8'b00111011, 8'b00101000,
      8'b01100z01, 8'b00011111, 8'b01111011, 8'b00001111, 8'b011110x1, 8'b00001100, 8'b00101110,
      8'b00000110, 8'b011011z1, 8'b0000101x, 8'b01111010, 8'b00101011, 8'b00010z10, 8'b00111101,
      8'b0011010z, 8'b01101000, 8'b01001110, 8'b0110010z, 8'b00111100, 8'b00111001, 8'b00010010,
      8'b0010101z, 8'b00111z11, 8'b010110z1, 8'b00101111, 8'b01101011, 8'b01001101, 8'b01111z1z,
      8'b01101z1z, 8'b01000110, 8'b00111010, 8'b011000z1, 8'b00000000, 8'b00111x00, 8'b001111z1};
    {b, a, v} = trace[0][3:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][7];
      if (i + 1 < $size(trace)) {b, a, v} <= trace[i + 1][3:0];
      g = trace[i][6]; c <= trace[i][5]; #0 d = trace[i][4];
      #5 {g, c, d} = 0;
    end
  end
endmodule
