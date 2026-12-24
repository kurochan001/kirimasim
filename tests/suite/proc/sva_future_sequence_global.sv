/*
:name: sva_future_sequence_global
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
:expected_stdout: @sva_future_sequence_global.expected
*/
module top;
  bit g, c, d, b, r;
  logic a;
  logic [1:0] v;
  int t;
  global clocking @(posedge g); endclocking
  sequence s; $changing_gclk(v) ##1 b; endsequence
  assert property (@$global_clock s |=> a) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic logic [7:0] trace [56] = '{
      8'b01101x01, 8'b01111010, 8'b01111001, 8'b01111000, 8'b01111001, 8'b01100100, 8'b01101001,
      8'b00000001, 8'b01111zxx, 8'b011111x1, 8'b01101110, 8'b01111111, 8'b000111x1, 8'b011011z0,
      8'b00001000, 8'b01111101, 8'b011010x0, 8'b00001z01, 8'b01111111, 8'b011011z1, 8'b01110001,
      8'b01110z0z, 8'b01101110, 8'b01111001, 8'b011010x1, 8'b011110z0, 8'b01111zx1, 8'b000110z1,
      8'b01111x01, 8'b01101011, 8'b01101x10, 8'b01111z00, 8'b00001x1x, 8'b01111100, 8'b01111101,
      8'b01110100, 8'b01111100, 8'b01111100, 8'b01111010, 8'b0111110z, 8'b011011z0, 8'b01101110,
      8'b011110x1, 8'b01111110, 8'b01100010, 8'b01100001, 8'b01111100, 8'b011100x1, 8'b01101x01,
      8'b011011z1, 8'b01101110, 8'b00010011, 8'b01101010, 8'b01101110, 8'b01111110, 8'b01111x10};
    {b, a, v} = trace[0][3:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][7];
      if (i + 1 < $size(trace)) {b, a, v} <= trace[i + 1][3:0];
      g = trace[i][6]; c = trace[i][5]; #0 d = trace[i][4];
      #5 {g, c, d} = 0;
    end
  end
endmodule
