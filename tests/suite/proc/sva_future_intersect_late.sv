/*
:name: sva_future_intersect_late
:description: functions of the next global tick in one place of a property, against the Annex F oracle
:tags: proc assert
:type: simulation
:lrm: 1800-2023 14.14 16.9.4 F.5
:oracle: spec
:spec_check: ai
:fourstate: yes
:nondeterministic: no
:generator: gen_sva_future_matrix.py@1
:top_module: top
:expected_stdout: @sva_future_intersect_late.expected
*/
module top;
  bit g, c, d, b, r;
  logic a;
  logic [1:0] v;
  int t;
  global clocking @(posedge g); endclocking
  assert property (@(posedge c) ($changing_gclk(v) ##1 b) intersect (b ##1 $future_gclk(b))) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic logic [7:0] trace [56] = '{
      8'b011110z1, 8'b00111111, 8'b00111x10, 8'b0110101x, 8'b0000100x, 8'b01000000, 8'b00111100,
      8'b00011000, 8'b01110100, 8'b0000101x, 8'b001100x0, 8'b00111110, 8'b01101101, 8'b00110x11,
      8'b01111110, 8'b0011101x, 8'b01010z10, 8'b01011111, 8'b0111001x, 8'b01011x01, 8'b00011z1x,
      8'b00001001, 8'b011000x0, 8'b00001001, 8'b01110101, 8'b00001000, 8'b0001101z, 8'b01101100,
      8'b01101111, 8'b00110z10, 8'b00110x00, 8'b01101011, 8'b00111000, 8'b00000000, 8'b0101100x,
      8'b011011z0, 8'b00011011, 8'b00001001, 8'b00010100, 8'b01101z10, 8'b00110010, 8'b00111z01,
      8'b01111100, 8'b00101100, 8'b01111100, 8'b01010000, 8'b00010010, 8'b0011001z, 8'b00101000,
      8'b0111110z, 8'b00001001, 8'b01000010, 8'b01111z00, 8'b00001000, 8'b00101000, 8'b00100110};
    {b, a, v} = trace[0][3:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][7];
      if (i + 1 < $size(trace)) {b, a, v} <= trace[i + 1][3:0];
      g = trace[i][6]; c <= trace[i][5]; #0 d = trace[i][4];
      #5 {g, c, d} = 0;
    end
  end
endmodule
