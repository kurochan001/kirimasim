/*
:name: sva_future_nonconsecutive_late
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
:expected_stdout: @sva_future_nonconsecutive_late.expected
*/
module top;
  bit g, c, d, b, r;
  logic a;
  logic [1:0] v;
  int t;
  global clocking @(posedge g); endclocking
  assert property (@(posedge c) b |=> $changing_gclk(v)[=1] ##1 b) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic logic [7:0] trace [56] = '{
      8'b01100100, 8'b00000011, 8'b00110110, 8'b00111111, 8'b00101110, 8'b00111010, 8'b01000110,
      8'b01001000, 8'b00100z11, 8'b01011010, 8'b01101111, 8'b00001z10, 8'b00101zx0, 8'b0100100z,
      8'b01010x00, 8'b0010101z, 8'b00010001, 8'b00111001, 8'b01111001, 8'b00011011, 8'b00111000,
      8'b0110110x, 8'b00101101, 8'b01111x00, 8'b00101000, 8'b00011x10, 8'b00001011, 8'b00100x11,
      8'b01111z01, 8'b00111000, 8'b01101110, 8'b00101100, 8'b01001101, 8'b011010z1, 8'b0110101x,
      8'b00011110, 8'b00111011, 8'b011100z1, 8'b01010zx0, 8'b00101zz1, 8'b00110101, 8'b00101000,
      8'b00110001, 8'b00001110, 8'b01010100, 8'b00100100, 8'b0101110x, 8'b00010000, 8'b00100zx0,
      8'b00100000, 8'b0111100x, 8'b00101001, 8'b010011x0, 8'b00001x11, 8'b0011101x, 8'b00111010};
    {b, a, v} = trace[0][3:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][7];
      if (i + 1 < $size(trace)) {b, a, v} <= trace[i + 1][3:0];
      g = trace[i][6]; c <= trace[i][5]; #0 d = trace[i][4];
      #5 {g, c, d} = 0;
    end
  end
endmodule
