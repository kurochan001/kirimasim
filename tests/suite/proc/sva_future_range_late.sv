/*
:name: sva_future_range_late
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
:expected_stdout: @sva_future_range_late.expected
*/
module top;
  bit g, c, d, b, r;
  logic a;
  logic [1:0] v;
  int t;
  global clocking @(posedge g); endclocking
  assert property (@(posedge c) b ##[1:2] $changing_gclk(v)) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic logic [7:0] trace [56] = '{
      8'b00000x01, 8'b011000x1, 8'b01010010, 8'b00001110, 8'b011100z1, 8'b00111001, 8'b01011000,
      8'b01000101, 8'b00101111, 8'b00111xz0, 8'b000010x1, 8'b00101100, 8'b01001001, 8'b00110z0x,
      8'b00111111, 8'b001000x0, 8'b00111110, 8'b01100111, 8'b00110010, 8'b0001101x, 8'b0110000z,
      8'b00101110, 8'b01000x01, 8'b00111100, 8'b00011100, 8'b00111110, 8'b00011011, 8'b00000z1x,
      8'b00100xx0, 8'b0001110z, 8'b001101z0, 8'b00010001, 8'b01001000, 8'b0010100z, 8'b01111001,
      8'b00111000, 8'b00111000, 8'b0101101x, 8'b0111101z, 8'b01011000, 8'b00101001, 8'b01101001,
      8'b01110101, 8'b011110z0, 8'b01111z10, 8'b00110001, 8'b00001110, 8'b00111011, 8'b00001000,
      8'b01111001, 8'b0111101z, 8'b01111100, 8'b011011x0, 8'b00001001, 8'b001011x1, 8'b00101z11};
    {b, a, v} = trace[0][3:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][7];
      if (i + 1 < $size(trace)) {b, a, v} <= trace[i + 1][3:0];
      g = trace[i][6]; c <= trace[i][5]; #0 d = trace[i][4];
      #5 {g, c, d} = 0;
    end
  end
endmodule
