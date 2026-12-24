/*
:name: sva_future_until_global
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
:expected_stdout: @sva_future_until_global.expected
*/
module top;
  bit g, c, d, b, r;
  logic a;
  logic [1:0] v;
  int t;
  global clocking @(posedge g); endclocking
  assert property (@$global_clock b s_until $changing_gclk(v)) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic logic [7:0] trace [56] = '{
      8'b01101111, 8'b0001110z, 8'b01111110, 8'b00010110, 8'b01110x10, 8'b01101x0x, 8'b0000101z,
      8'b011011x0, 8'b01111110, 8'b01101z11, 8'b00001xx0, 8'b011100z1, 8'b00001000, 8'b00011001,
      8'b01100110, 8'b0000100z, 8'b01111010, 8'b011111x1, 8'b00011x11, 8'b01100x11, 8'b01100001,
      8'b01111000, 8'b01101x00, 8'b0111010z, 8'b01111010, 8'b00000001, 8'b01101011, 8'b00011011,
      8'b01110011, 8'b0110010x, 8'b01101z10, 8'b0110110z, 8'b011010xx, 8'b0001101x, 8'b01101101,
      8'b011101x1, 8'b01111111, 8'b01101000, 8'b0110001z, 8'b01111100, 8'b011101z0, 8'b011110z1,
      8'b00010011, 8'b0110101x, 8'b0110001z, 8'b01101001, 8'b01110x11, 8'b000000zz, 8'b00011101,
      8'b01101000, 8'b01100z00, 8'b0111101z, 8'b01101001, 8'b00011110, 8'b01110010, 8'b0001100x};
    {b, a, v} = trace[0][3:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][7];
      if (i + 1 < $size(trace)) {b, a, v} <= trace[i + 1][3:0];
      g = trace[i][6]; c = trace[i][5]; #0 d = trace[i][4];
      #5 {g, c, d} = 0;
    end
  end
endmodule
