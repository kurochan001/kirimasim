/*
:name: sva_future_abort_late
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
:expected_stdout: @sva_future_abort_late.expected
*/
module top;
  bit g, c, d, b, r;
  logic a;
  logic [1:0] v;
  int t;
  global clocking @(posedge g); endclocking
  assert property (@(posedge c) sync_accept_on ($changing_gclk(v)) (b |=> a)) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic logic [7:0] trace [56] = '{
      8'b01001100, 8'b00100x0z, 8'b01101001, 8'b00111010, 8'b01101x11, 8'b00110100, 8'b01111110,
      8'b000101z1, 8'b01101011, 8'b00100001, 8'b01100111, 8'b01111x11, 8'b00111x01, 8'b01101111,
      8'b00010001, 8'b0001100z, 8'b0010101x, 8'b01111001, 8'b00001x11, 8'b01111x1x, 8'b01111001,
      8'b0101100z, 8'b001110xz, 8'b01010110, 8'b00001x00, 8'b01011100, 8'b00101111, 8'b01111x0x,
      8'b00001101, 8'b01001z11, 8'b0000110z, 8'b00101111, 8'b00101z01, 8'b00011010, 8'b00011z11,
      8'b01111zzz, 8'b00111x0z, 8'b00111011, 8'b00101x01, 8'b01001101, 8'b00011001, 8'b01010101,
      8'b00001100, 8'b00111010, 8'b001100z1, 8'b0100100x, 8'b01001000, 8'b00011101, 8'b00011010,
      8'b00011110, 8'b00011111, 8'b000100z1, 8'b00010x10, 8'b00010101, 8'b00111010, 8'b00111100};
    {b, a, v} = trace[0][3:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][7];
      if (i + 1 < $size(trace)) {b, a, v} <= trace[i + 1][3:0];
      g = trace[i][6]; c <= trace[i][5]; #0 d = trace[i][4];
      #5 {g, c, d} = 0;
    end
  end
endmodule
