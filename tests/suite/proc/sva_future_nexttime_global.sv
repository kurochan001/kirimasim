/*
:name: sva_future_nexttime_global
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
:expected_stdout: @sva_future_nexttime_global.expected
*/
module top;
  bit g, c, d, b, r;
  logic a;
  logic [1:0] v;
  int t;
  global clocking @(posedge g); endclocking
  assert property (@$global_clock nexttime $changing_gclk(v)) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic logic [7:0] trace [56] = '{
      8'b0110100z, 8'b00001100, 8'b01101x11, 8'b011010xx, 8'b00011011, 8'b00011z11, 8'b01111z11,
      8'b011110zz, 8'b011011z0, 8'b00001111, 8'b011110x1, 8'b00001000, 8'b01111000, 8'b01101011,
      8'b01111z00, 8'b011010xx, 8'b011010x1, 8'b01110011, 8'b01100010, 8'b01100111, 8'b011110x0,
      8'b0111100x, 8'b01111011, 8'b01101000, 8'b01101110, 8'b0111100z, 8'b01110011, 8'b0111100z,
      8'b0111111x, 8'b01100zz1, 8'b011111x0, 8'b01100001, 8'b01101x10, 8'b011110xx, 8'b01101010,
      8'b00011101, 8'b00011100, 8'b01111001, 8'b011011xz, 8'b01101101, 8'b0110100x, 8'b000010x0,
      8'b01110110, 8'b00011101, 8'b01101z00, 8'b000001z0, 8'b01110z00, 8'b0111111z, 8'b011010x0,
      8'b01101000, 8'b01110101, 8'b00001x11, 8'b01111111, 8'b0001000x, 8'b01110x0x, 8'b01110111};
    {b, a, v} = trace[0][3:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][7];
      if (i + 1 < $size(trace)) {b, a, v} <= trace[i + 1][3:0];
      g = trace[i][6]; c = trace[i][5]; #0 d = trace[i][4];
      #5 {g, c, d} = 0;
    end
  end
endmodule
