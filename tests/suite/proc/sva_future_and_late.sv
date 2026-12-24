/*
:name: sva_future_and_late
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
:expected_stdout: @sva_future_and_late.expected
*/
module top;
  bit g, c, d, b, r;
  logic a;
  logic [1:0] v;
  int t;
  global clocking @(posedge g); endclocking
  assert property (@(posedge c) (b ##1 $changing_gclk(v)) and (a |-> $future_gclk(b))) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic logic [7:0] trace [56] = '{
      8'b01000011, 8'b00011000, 8'b01101001, 8'b01011001, 8'b01011111, 8'b0110101x, 8'b00101010,
      8'b00010zz1, 8'b011011x0, 8'b00010111, 8'b00110111, 8'b000001z0, 8'b0001001x, 8'b011010z0,
      8'b01110010, 8'b00110101, 8'b00101000, 8'b01011110, 8'b00110100, 8'b00111111, 8'b0100100x,
      8'b00100100, 8'b00011111, 8'b0101111x, 8'b0001101z, 8'b01011011, 8'b00001001, 8'b0111111z,
      8'b01111100, 8'b00100100, 8'b01110z0x, 8'b0110110x, 8'b000111x0, 8'b001101z0, 8'b01100z11,
      8'b00011101, 8'b01011000, 8'b0111111x, 8'b011010x0, 8'b0010010x, 8'b0010000z, 8'b01011011,
      8'b01111x11, 8'b0110100z, 8'b0011101z, 8'b00011001, 8'b01011001, 8'b0000101x, 8'b0001100x,
      8'b01100100, 8'b00011100, 8'b010010z0, 8'b00001x10, 8'b00001110, 8'b00101110, 8'b001111x0};
    {b, a, v} = trace[0][3:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][7];
      if (i + 1 < $size(trace)) {b, a, v} <= trace[i + 1][3:0];
      g = trace[i][6]; c <= trace[i][5]; #0 d = trace[i][4];
      #5 {g, c, d} = 0;
    end
  end
endmodule
