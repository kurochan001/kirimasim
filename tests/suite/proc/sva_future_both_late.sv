/*
:name: sva_future_both_late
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
:expected_stdout: @sva_future_both_late.expected
*/
module top;
  bit g, c, d, b, r;
  logic a;
  logic [1:0] v;
  int t;
  global clocking @(posedge g); endclocking
  assert property (@(posedge c) $changing_gclk(v) |=> $future_gclk(b) ##1 $changing_gclk(v)) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic logic [7:0] trace [56] = '{
      8'b01111101, 8'b0100101x, 8'b01011100, 8'b01111101, 8'b00101001, 8'b00110000, 8'b00110010,
      8'b01111011, 8'b00110000, 8'b01010001, 8'b01101000, 8'b00001001, 8'b0101001z, 8'b0001100x,
      8'b01111101, 8'b0000100x, 8'b01001111, 8'b00111z01, 8'b00001001, 8'b01010110, 8'b00011000,
      8'b01001111, 8'b01101x11, 8'b00001100, 8'b0100010x, 8'b010010z0, 8'b011101x0, 8'b00101101,
      8'b01101010, 8'b01110101, 8'b00101xz0, 8'b00100111, 8'b000011z1, 8'b00001x10, 8'b00001001,
      8'b0000100z, 8'b01100x10, 8'b01001010, 8'b01011100, 8'b010101z0, 8'b00111111, 8'b00111001,
      8'b00111011, 8'b011011z0, 8'b00101x11, 8'b00001101, 8'b01101z01, 8'b00110010, 8'b01010101,
      8'b000000xz, 8'b01100010, 8'b00101011, 8'b01110110, 8'b00001001, 8'b00110101, 8'b00101010};
    {b, a, v} = trace[0][3:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][7];
      if (i + 1 < $size(trace)) {b, a, v} <= trace[i + 1][3:0];
      g = trace[i][6]; c <= trace[i][5]; #0 d = trace[i][4];
      #5 {g, c, d} = 0;
    end
  end
endmodule
