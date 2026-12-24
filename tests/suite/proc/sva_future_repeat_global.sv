/*
:name: sva_future_repeat_global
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
:expected_stdout: @sva_future_repeat_global.expected
*/
module top;
  bit g, c, d, b, r;
  logic a;
  logic [1:0] v;
  int t;
  global clocking @(posedge g); endclocking
  assert property (@$global_clock $changing_gclk(v)[*1:2] ##1 a) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic logic [7:0] trace [56] = '{
      8'b000000zz, 8'b01101100, 8'b00000110, 8'b00011x00, 8'b01111000, 8'b01100z00, 8'b00011z10,
      8'b01111z00, 8'b00011110, 8'b01101111, 8'b01101010, 8'b000101z1, 8'b01101110, 8'b01100000,
      8'b01110010, 8'b000011x1, 8'b01100011, 8'b01111000, 8'b01101000, 8'b01101z01, 8'b01101110,
      8'b000110z1, 8'b01110111, 8'b0111100z, 8'b01101010, 8'b0111110x, 8'b01111001, 8'b01101001,
      8'b01111111, 8'b01101110, 8'b01110011, 8'b011011z0, 8'b011001x0, 8'b011001x1, 8'b00011011,
      8'b01111z11, 8'b0001101z, 8'b000011z0, 8'b01101100, 8'b0110101z, 8'b01101101, 8'b011111zx,
      8'b01111100, 8'b01111110, 8'b00001x01, 8'b011001x1, 8'b00010101, 8'b01100110, 8'b0111011x,
      8'b01101110, 8'b00001100, 8'b00000011, 8'b01111011, 8'b0111111x, 8'b00000111, 8'b01101001};
    {b, a, v} = trace[0][3:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][7];
      if (i + 1 < $size(trace)) {b, a, v} <= trace[i + 1][3:0];
      g = trace[i][6]; c = trace[i][5]; #0 d = trace[i][4];
      #5 {g, c, d} = 0;
    end
  end
endmodule
