/*
:name: sva_future_throughout_late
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
:expected_stdout: @sva_future_throughout_late.expected
*/
module top;
  bit g, c, d, b, r;
  logic a;
  logic [1:0] v;
  int t;
  global clocking @(posedge g); endclocking
  assert property (@(posedge c) b |-> $changing_gclk(v) throughout (b ##[1:2] b)) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic logic [7:0] trace [56] = '{
      8'b00100010, 8'b010101x1, 8'b00000101, 8'b0111100x, 8'b000000z1, 8'b010100x1, 8'b0011110x,
      8'b0110001z, 8'b00011x1x, 8'b0100111z, 8'b01000000, 8'b00010011, 8'b01111100, 8'b01111x00,
      8'b011011x0, 8'b000010xz, 8'b010000x0, 8'b01100x01, 8'b00010000, 8'b01101011, 8'b01101x01,
      8'b00111101, 8'b00101010, 8'b00111110, 8'b00111010, 8'b00100100, 8'b0110001x, 8'b00011000,
      8'b01111100, 8'b01101100, 8'b01111010, 8'b01101010, 8'b00001100, 8'b0111110x, 8'b00001011,
      8'b01001111, 8'b01001010, 8'b00111000, 8'b01000101, 8'b00110zz0, 8'b00101010, 8'b01001101,
      8'b00011001, 8'b01100x11, 8'b001101z0, 8'b00001100, 8'b01011111, 8'b0010110x, 8'b00101010,
      8'b01010100, 8'b0101111z, 8'b00011z01, 8'b01110001, 8'b00011100, 8'b00110101, 8'b00100011};
    {b, a, v} = trace[0][3:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][7];
      if (i + 1 < $size(trace)) {b, a, v} <= trace[i + 1][3:0];
      g = trace[i][6]; c <= trace[i][5]; #0 d = trace[i][4];
      #5 {g, c, d} = 0;
    end
  end
endmodule
