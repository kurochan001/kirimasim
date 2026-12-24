/*
:name: sva_future_and_global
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
:expected_stdout: @sva_future_and_global.expected
*/
module top;
  bit g, c, d, b, r;
  logic a;
  logic [1:0] v;
  int t;
  global clocking @(posedge g); endclocking
  assert property (@$global_clock (b ##1 $changing_gclk(v)) and (a |-> $future_gclk(b))) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic logic [7:0] trace [56] = '{
      8'b00011111, 8'b01101011, 8'b01100001, 8'b01111111, 8'b000110x0, 8'b01111111, 8'b011011z1,
      8'b01100111, 8'b00001100, 8'b000100z0, 8'b01111000, 8'b01111101, 8'b01101111, 8'b01101110,
      8'b011111z0, 8'b01111100, 8'b01100100, 8'b00001001, 8'b01111000, 8'b0110100x, 8'b01111010,
      8'b01101101, 8'b01100000, 8'b01101000, 8'b01110000, 8'b01111z01, 8'b00000010, 8'b01101xx0,
      8'b01110z01, 8'b000011x0, 8'b01100010, 8'b01100xz1, 8'b011100xx, 8'b000011x1, 8'b00001x00,
      8'b000000x0, 8'b011001zz, 8'b01101x01, 8'b01100x01, 8'b000100x1, 8'b00001100, 8'b0111111x,
      8'b01111000, 8'b00010001, 8'b01111011, 8'b011111z0, 8'b01101111, 8'b01101111, 8'b00001111,
      8'b01110001, 8'b01101010, 8'b00011011, 8'b011110z1, 8'b00001000, 8'b0111101z, 8'b011110x0};
    {b, a, v} = trace[0][3:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][7];
      if (i + 1 < $size(trace)) {b, a, v} <= trace[i + 1][3:0];
      g = trace[i][6]; c = trace[i][5]; #0 d = trace[i][4];
      #5 {g, c, d} = 0;
    end
  end
endmodule
