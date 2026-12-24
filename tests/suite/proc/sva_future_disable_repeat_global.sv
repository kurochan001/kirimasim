/*
:name: sva_future_disable_repeat_global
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
:expected_stdout: @sva_future_disable_repeat_global.expected
*/
module top;
  bit g, c, d, b, r;
  logic a;
  logic [1:0] v;
  int t;
  global clocking @(posedge g); endclocking
  assert property (@$global_clock disable iff (r) $changing_gclk(v)[*1:2] ##1 a) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic logic [7:0] trace [56] = '{
      8'b01111x00, 8'b01111110, 8'b01110000, 8'b01111010, 8'b00011100, 8'b11101010, 8'b01110x01,
      8'b0110011x, 8'b01100100, 8'b011111x0, 8'b00011010, 8'b01111001, 8'b01101011, 8'b01111111,
      8'b111111zx, 8'b01110101, 8'b00001010, 8'b01111001, 8'b011111z0, 8'b01111z1z, 8'b01101010,
      8'b01110111, 8'b01111x1x, 8'b111100x0, 8'b00011011, 8'b01111001, 8'b01110x11, 8'b0001111z,
      8'b011010x0, 8'b01100z10, 8'b01101010, 8'b00011000, 8'b01101101, 8'b11101101, 8'b01101110,
      8'b01111111, 8'b01101000, 8'b01111101, 8'b11111111, 8'b01111x00, 8'b10000000, 8'b011000x1,
      8'b0111101x, 8'b0110001x, 8'b01111110, 8'b011110z0, 8'b000110zz, 8'b00010110, 8'b01101110,
      8'b01110100, 8'b000101z1, 8'b01110100, 8'b1111111x, 8'b00001100, 8'b01101001, 8'b01110xz1};
    {b, a, v} = trace[0][3:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][7];
      if (i + 1 < $size(trace)) {b, a, v} <= trace[i + 1][3:0];
      g = trace[i][6]; c = trace[i][5]; #0 d = trace[i][4];
      #5 {g, c, d} = 0;
    end
  end
endmodule
