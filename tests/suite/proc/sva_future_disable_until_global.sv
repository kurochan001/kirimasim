/*
:name: sva_future_disable_until_global
:description: a disable condition between the ticks, against the Annex F oracle
:tags: proc assert
:type: simulation
:lrm: 1800-2023 14.14 16.9.4 F.5
:oracle: spec
:spec_check: ai
:fourstate: yes
:nondeterministic: no
:generator: gen_sva_future_matrix.py@1
:top_module: top
:expected_stdout: @sva_future_disable_until_global.expected
*/
module top;
  bit g, c, d, b, r;
  logic a;
  logic [1:0] v;
  int t;
  global clocking @(posedge g); endclocking
  assert property (@$global_clock disable iff (r) b s_until $changing_gclk(v)) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic logic [7:0] trace [56] = '{
      8'b0000010x, 8'b01111111, 8'b01101011, 8'b000110z0, 8'b00001000, 8'b00001010, 8'b11111100,
      8'b01101001, 8'b0110110z, 8'b11101110, 8'b0110000z, 8'b01111001, 8'b11111z11, 8'b0110101x,
      8'b000011z0, 8'b00000111, 8'b000101x1, 8'b01101000, 8'b01101z00, 8'b01111011, 8'b00010000,
      8'b00000011, 8'b01101111, 8'b01101100, 8'b00011011, 8'b01111110, 8'b01101zz0, 8'b11101011,
      8'b01111011, 8'b011101x0, 8'b01100100, 8'b00001001, 8'b01111x0z, 8'b11111010, 8'b11111010,
      8'b01101z11, 8'b11101000, 8'b01100x11, 8'b0111111x, 8'b01110x10, 8'b01100111, 8'b01111001,
      8'b01101011, 8'b011011z0, 8'b01100110, 8'b01111110, 8'b00000111, 8'b00011x00, 8'b0001111z,
      8'b01101111, 8'b01111z00, 8'b01111z01, 8'b0110101z, 8'b000010x1, 8'b00000101, 8'b0111111x};
    {b, a, v} = trace[0][3:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][7];
      if (i + 1 < $size(trace)) {b, a, v} <= trace[i + 1][3:0];
      g = trace[i][6]; c = trace[i][5]; #0 d = trace[i][4];
      #5 {g, c, d} = 0;
    end
  end
endmodule
