/*
:name: sva_future_fn_rising_early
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
:expected_stdout: @sva_future_fn_rising_early.expected
*/
module top;
  bit g, c, d, b, r;
  logic a;
  logic [1:0] v;
  int t;
  global clocking @(posedge g); endclocking
  assert property (@(posedge c) b |-> $rising_gclk(a)) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic logic [7:0] trace [56] = '{
      8'b00111110, 8'b0010111z, 8'b00101000, 8'b00101000, 8'b010100x1, 8'b00010110, 8'b00101110,
      8'b01100001, 8'b011110x0, 8'b01010010, 8'b011010x0, 8'b01011x01, 8'b0111110z, 8'b00000011,
      8'b01111x01, 8'b00011011, 8'b01011zz0, 8'b00111110, 8'b01001001, 8'b00000zz0, 8'b0010101z,
      8'b00111000, 8'b00000010, 8'b00011101, 8'b001010x1, 8'b01001111, 8'b00101x11, 8'b00001000,
      8'b010110z1, 8'b00110z10, 8'b01000110, 8'b00101x00, 8'b00101z11, 8'b01101001, 8'b01100010,
      8'b0001010z, 8'b00101x11, 8'b00101110, 8'b001001x1, 8'b01010101, 8'b001011z0, 8'b01011111,
      8'b00010010, 8'b00010100, 8'b0110110z, 8'b0111101x, 8'b01010100, 8'b0110111x, 8'b01111100,
      8'b01011100, 8'b0000101x, 8'b00001110, 8'b00010z01, 8'b00011111, 8'b00101111, 8'b00111001};
    {b, a, v} = trace[0][3:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][7];
      if (i + 1 < $size(trace)) {b, a, v} <= trace[i + 1][3:0];
      c = trace[i][5]; g <= trace[i][6]; #0 d = trace[i][4];
      #5 {g, c, d} = 0;
    end
  end
endmodule
