/*
:name: sva_future_fn_past_late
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
:expected_stdout: @sva_future_fn_past_late.expected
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
      8'b01000100, 8'b0101111z, 8'b00110110, 8'b01101000, 8'b00001z10, 8'b01000010, 8'b00011010,
      8'b01101001, 8'b0110111x, 8'b00101000, 8'b00110111, 8'b01010111, 8'b00001011, 8'b00111110,
      8'b000110xz, 8'b01110101, 8'b01110001, 8'b01111101, 8'b00110101, 8'b01111011, 8'b00010001,
      8'b01101z1z, 8'b00101z10, 8'b00100000, 8'b000000x0, 8'b00101x00, 8'b00001110, 8'b01111100,
      8'b01111z0z, 8'b01110010, 8'b01111001, 8'b01101x10, 8'b01100110, 8'b01110z0z, 8'b0010111z,
      8'b011101x1, 8'b00011010, 8'b01001111, 8'b01101000, 8'b001111x0, 8'b00101z0z, 8'b0110011x,
      8'b0010101x, 8'b01100z00, 8'b01011x11, 8'b0101011z, 8'b00010z01, 8'b0001111z, 8'b01001001,
      8'b0001011x, 8'b0000110z, 8'b00011101, 8'b00011111, 8'b00011101, 8'b00100001, 8'b00101111};
    {b, a, v} = trace[0][3:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][7];
      if (i + 1 < $size(trace)) {b, a, v} <= trace[i + 1][3:0];
      g = trace[i][6]; c <= trace[i][5]; #0 d = trace[i][4];
      #5 {g, c, d} = 0;
    end
  end
endmodule
