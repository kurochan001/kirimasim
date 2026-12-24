/*
:name: sva_future_abort_global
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
:expected_stdout: @sva_future_abort_global.expected
*/
module top;
  bit g, c, d, b, r;
  logic a;
  logic [1:0] v;
  int t;
  global clocking @(posedge g); endclocking
  assert property (@$global_clock sync_accept_on ($changing_gclk(v)) (b |=> a)) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic logic [7:0] trace [56] = '{
      8'b011111x1, 8'b011010x0, 8'b00010001, 8'b01100x01, 8'b01101101, 8'b00001001, 8'b00001010,
      8'b01100010, 8'b01110000, 8'b01110110, 8'b01101111, 8'b01101101, 8'b00011z10, 8'b00011101,
      8'b01110110, 8'b01101x11, 8'b00011z01, 8'b000011x1, 8'b01111zz0, 8'b0110101z, 8'b0111110x,
      8'b01110100, 8'b00010111, 8'b0110101z, 8'b01111101, 8'b01110011, 8'b01101zz1, 8'b011010x1,
      8'b01111100, 8'b00001010, 8'b01111z1x, 8'b01111101, 8'b01101111, 8'b0111100z, 8'b01111110,
      8'b000110x1, 8'b01100100, 8'b01100100, 8'b0110001z, 8'b01101110, 8'b00011110, 8'b01111010,
      8'b011001z0, 8'b01101111, 8'b00011000, 8'b011111zx, 8'b011111x1, 8'b00011z00, 8'b0111111z,
      8'b01101011, 8'b01101100, 8'b01111100, 8'b00001111, 8'b01101x10, 8'b01101001, 8'b01101z0x};
    {b, a, v} = trace[0][3:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][7];
      if (i + 1 < $size(trace)) {b, a, v} <= trace[i + 1][3:0];
      g = trace[i][6]; c = trace[i][5]; #0 d = trace[i][4];
      #5 {g, c, d} = 0;
    end
  end
endmodule
