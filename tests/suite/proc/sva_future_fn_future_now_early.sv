/*
:name: sva_future_fn_future_now_early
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
:expected_stdout: @sva_future_fn_future_now_early.expected
*/
module top;
  bit g, c, d, b, r;
  logic a;
  logic [1:0] v;
  int t;
  global clocking @(posedge g); endclocking
  assert property (@(posedge c) b |-> $future_gclk(a) && !$sampled(a)) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic logic [7:0] trace [56] = '{
      8'b0110100z, 8'b00010z00, 8'b0011100x, 8'b00111011, 8'b011101zz, 8'b01101010, 8'b00001110,
      8'b01001100, 8'b01111101, 8'b011110zx, 8'b001101z0, 8'b01101110, 8'b00001101, 8'b01111000,
      8'b00111011, 8'b00100010, 8'b01111110, 8'b010111xz, 8'b01111110, 8'b01100100, 8'b00110100,
      8'b00101010, 8'b00101011, 8'b01111001, 8'b00101000, 8'b00110111, 8'b011101z0, 8'b01101111,
      8'b01101001, 8'b01011001, 8'b01100z1z, 8'b01101111, 8'b01011x00, 8'b01111001, 8'b01110000,
      8'b01101001, 8'b01111010, 8'b01001z10, 8'b00000101, 8'b01010101, 8'b00000110, 8'b00111101,
      8'b00101000, 8'b01011001, 8'b00101100, 8'b01111110, 8'b01110000, 8'b01111010, 8'b00000101,
      8'b00011110, 8'b00011001, 8'b00000100, 8'b00001zx1, 8'b00001000, 8'b00111z01, 8'b00111011};
    {b, a, v} = trace[0][3:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][7];
      if (i + 1 < $size(trace)) {b, a, v} <= trace[i + 1][3:0];
      c = trace[i][5]; g <= trace[i][6]; #0 d = trace[i][4];
      #5 {g, c, d} = 0;
    end
  end
endmodule
