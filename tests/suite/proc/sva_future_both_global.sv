/*
:name: sva_future_both_global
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
:expected_stdout: @sva_future_both_global.expected
*/
module top;
  bit g, c, d, b, r;
  logic a;
  logic [1:0] v;
  int t;
  global clocking @(posedge g); endclocking
  assert property (@$global_clock $changing_gclk(v) |=> $future_gclk(b) ##1 $changing_gclk(v)) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic logic [7:0] trace [56] = '{
      8'b01111000, 8'b01100000, 8'b00001xx1, 8'b01111z11, 8'b01101x01, 8'b01111000, 8'b01101x00,
      8'b01101x11, 8'b01111001, 8'b01101101, 8'b00000z00, 8'b0110110x, 8'b01100111, 8'b00010x1x,
      8'b011011x1, 8'b01101z0z, 8'b01101111, 8'b01100110, 8'b00001110, 8'b01100101, 8'b01110010,
      8'b01101110, 8'b00011z10, 8'b011110x0, 8'b0111101x, 8'b01111110, 8'b0110111x, 8'b01101000,
      8'b01111000, 8'b01110111, 8'b011000z1, 8'b01101x10, 8'b011101z0, 8'b01101000, 8'b00011x0x,
      8'b01111111, 8'b011101z1, 8'b00001101, 8'b01110000, 8'b00001111, 8'b01111001, 8'b01101110,
      8'b01110010, 8'b01110100, 8'b011000z0, 8'b01110001, 8'b00010100, 8'b0111110z, 8'b00000101,
      8'b01111z1x, 8'b01101001, 8'b01101010, 8'b00001111, 8'b01101011, 8'b01101010, 8'b01111101};
    {b, a, v} = trace[0][3:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][7];
      if (i + 1 < $size(trace)) {b, a, v} <= trace[i + 1][3:0];
      g = trace[i][6]; c = trace[i][5]; #0 d = trace[i][4];
      #5 {g, c, d} = 0;
    end
  end
endmodule
