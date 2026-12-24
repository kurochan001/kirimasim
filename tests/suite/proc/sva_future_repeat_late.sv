/*
:name: sva_future_repeat_late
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
:expected_stdout: @sva_future_repeat_late.expected
*/
module top;
  bit g, c, d, b, r;
  logic a;
  logic [1:0] v;
  int t;
  global clocking @(posedge g); endclocking
  assert property (@(posedge c) $changing_gclk(v)[*1:2] ##1 a) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic logic [7:0] trace [56] = '{
      8'b00100110, 8'b0011110z, 8'b01011000, 8'b01101100, 8'b01010z11, 8'b00111100, 8'b01011z1x,
      8'b01111zz1, 8'b01111010, 8'b011110z1, 8'b01111011, 8'b00101111, 8'b00101110, 8'b01110111,
      8'b01000110, 8'b01011111, 8'b000110z0, 8'b01101010, 8'b00101111, 8'b01111110, 8'b00101101,
      8'b01011000, 8'b01100101, 8'b00111011, 8'b01011010, 8'b00011110, 8'b01001100, 8'b010011x1,
      8'b00111110, 8'b00101010, 8'b00111001, 8'b01101011, 8'b0110100z, 8'b01100010, 8'b00011z00,
      8'b00101x01, 8'b00111110, 8'b0100111z, 8'b01000110, 8'b00111101, 8'b00011011, 8'b011110zx,
      8'b000111zz, 8'b01100100, 8'b00011x00, 8'b0101100x, 8'b00101011, 8'b01011001, 8'b01111100,
      8'b000010z1, 8'b01111110, 8'b00000z01, 8'b000100x1, 8'b00011111, 8'b00111z01, 8'b00111111};
    {b, a, v} = trace[0][3:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][7];
      if (i + 1 < $size(trace)) {b, a, v} <= trace[i + 1][3:0];
      g = trace[i][6]; c <= trace[i][5]; #0 d = trace[i][4];
      #5 {g, c, d} = 0;
    end
  end
endmodule
