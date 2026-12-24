/*
:name: sva_future_not_late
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
:expected_stdout: @sva_future_not_late.expected
*/
module top;
  bit g, c, d, b, r;
  logic a;
  logic [1:0] v;
  int t;
  global clocking @(posedge g); endclocking
  assert property (@(posedge c) not (b ##1 $changing_gclk(v))) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic logic [7:0] trace [56] = '{
      8'b01100010, 8'b01010000, 8'b01001110, 8'b01101010, 8'b01101000, 8'b01001100, 8'b00110110,
      8'b00101000, 8'b01100001, 8'b00111110, 8'b000100x0, 8'b010011zz, 8'b001010z0, 8'b00101z1x,
      8'b01101x00, 8'b00101101, 8'b01000100, 8'b0011110z, 8'b0110100z, 8'b000110zx, 8'b00110111,
      8'b01111100, 8'b00100110, 8'b01000111, 8'b01010101, 8'b001110x0, 8'b00100001, 8'b00110000,
      8'b011101z0, 8'b00101011, 8'b001101z0, 8'b00111100, 8'b00010000, 8'b0111011x, 8'b01001000,
      8'b01101x01, 8'b01000100, 8'b01111010, 8'b01001101, 8'b011101zz, 8'b00011000, 8'b01101z0z,
      8'b01000011, 8'b00000z01, 8'b00001001, 8'b000011x0, 8'b011000x1, 8'b00001011, 8'b00101111,
      8'b00011010, 8'b00011111, 8'b01111x10, 8'b01000110, 8'b000010z1, 8'b001100z0, 8'b00101110};
    {b, a, v} = trace[0][3:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][7];
      if (i + 1 < $size(trace)) {b, a, v} <= trace[i + 1][3:0];
      g = trace[i][6]; c <= trace[i][5]; #0 d = trace[i][4];
      #5 {g, c, d} = 0;
    end
  end
endmodule
