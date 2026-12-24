/*
:name: sva_future_fn_future_not_early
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
:expected_stdout: @sva_future_fn_future_not_early.expected
*/
module top;
  bit g, c, d, b, r;
  logic a;
  logic [1:0] v;
  int t;
  global clocking @(posedge g); endclocking
  assert property (@(posedge c) b |-> !$future_gclk(a)) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic logic [7:0] trace [56] = '{
      8'b01011000, 8'b01111010, 8'b01010011, 8'b01111111, 8'b00100z11, 8'b01100z10, 8'b01001110,
      8'b00111x00, 8'b011010x1, 8'b01110100, 8'b00100101, 8'b00111111, 8'b00011111, 8'b01000010,
      8'b01101111, 8'b00111110, 8'b01011zx0, 8'b00110101, 8'b00101111, 8'b0110000z, 8'b00001011,
      8'b01010x10, 8'b011011z1, 8'b00001010, 8'b00010001, 8'b00010011, 8'b01010z01, 8'b00101000,
      8'b001010z0, 8'b00011111, 8'b011011x1, 8'b01111011, 8'b01101z00, 8'b01111010, 8'b0000110x,
      8'b01101101, 8'b001011x0, 8'b01110001, 8'b001001z0, 8'b01101111, 8'b00011011, 8'b010001xz,
      8'b0111100z, 8'b00001000, 8'b00010100, 8'b001110z0, 8'b01011110, 8'b01110xz1, 8'b011010x0,
      8'b0110110x, 8'b01111111, 8'b0010001z, 8'b01101z01, 8'b000001z0, 8'b00110zx1, 8'b00101110};
    {b, a, v} = trace[0][3:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][7];
      if (i + 1 < $size(trace)) {b, a, v} <= trace[i + 1][3:0];
      c = trace[i][5]; g <= trace[i][6]; #0 d = trace[i][4];
      #5 {g, c, d} = 0;
    end
  end
endmodule
