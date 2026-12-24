/*
:name: sva_future_disable_until_late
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
:expected_stdout: @sva_future_disable_until_late.expected
*/
module top;
  bit g, c, d, b, r;
  logic a;
  logic [1:0] v;
  int t;
  global clocking @(posedge g); endclocking
  assert property (@(posedge c) disable iff (r) b s_until $changing_gclk(v)) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic logic [7:0] trace [56] = '{
      8'b01011010, 8'b00100zz0, 8'b00111x1x, 8'b01101011, 8'b01110000, 8'b01110001, 8'b01111111,
      8'b01000101, 8'b10110100, 8'b00011x00, 8'b0100101z, 8'b01110001, 8'b01111xz0, 8'b10101111,
      8'b00011111, 8'b100110x0, 8'b01010110, 8'b00101001, 8'b00011111, 8'b00110111, 8'b01101xz1,
      8'b01010001, 8'b0111111x, 8'b011001x1, 8'b00000011, 8'b00011x01, 8'b01101101, 8'b01000z00,
      8'b1011111z, 8'b00011zx1, 8'b1011100z, 8'b01010x11, 8'b0110111x, 8'b0110001x, 8'b00111011,
      8'b11101110, 8'b01010000, 8'b01101001, 8'b0110110x, 8'b00010110, 8'b01010100, 8'b0010111z,
      8'b10000110, 8'b00101001, 8'b01111x01, 8'b01101111, 8'b0001110z, 8'b00111111, 8'b00101x10,
      8'b01111x1x, 8'b00001100, 8'b00001x10, 8'b0111111x, 8'b0001000x, 8'b00100010, 8'b00101000};
    {b, a, v} = trace[0][3:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][7];
      if (i + 1 < $size(trace)) {b, a, v} <= trace[i + 1][3:0];
      g = trace[i][6]; c <= trace[i][5]; #0 d = trace[i][4];
      #5 {g, c, d} = 0;
    end
  end
endmodule
