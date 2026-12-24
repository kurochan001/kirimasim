/*
:name: sva_future_fn_future_now_late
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
:expected_stdout: @sva_future_fn_future_now_late.expected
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
      8'b01101110, 8'b00010110, 8'b00011101, 8'b01001111, 8'b01010010, 8'b00001101, 8'b01100110,
      8'b0101011x, 8'b01011x01, 8'b00001100, 8'b00000z00, 8'b01110110, 8'b001111z1, 8'b01011011,
      8'b0111100z, 8'b00101z0x, 8'b00100100, 8'b01111010, 8'b00101101, 8'b0011101x, 8'b01110001,
      8'b01101010, 8'b01101z00, 8'b01011100, 8'b00101z10, 8'b01001111, 8'b00011000, 8'b00011000,
      8'b00111110, 8'b01110110, 8'b0111100z, 8'b0010110z, 8'b00101111, 8'b01011001, 8'b0101111x,
      8'b00100100, 8'b00000010, 8'b001111z0, 8'b010011zx, 8'b00011011, 8'b00011zz0, 8'b001001zx,
      8'b00001010, 8'b01011001, 8'b00001100, 8'b00101001, 8'b00101011, 8'b01111010, 8'b00001101,
      8'b011110x1, 8'b00101101, 8'b01001101, 8'b0000111z, 8'b00001x11, 8'b00101011, 8'b001101x1};
    {b, a, v} = trace[0][3:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][7];
      if (i + 1 < $size(trace)) {b, a, v} <= trace[i + 1][3:0];
      g = trace[i][6]; c <= trace[i][5]; #0 d = trace[i][4];
      #5 {g, c, d} = 0;
    end
  end
endmodule
