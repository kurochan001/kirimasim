/*
:name: sva_future_reject_late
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
:expected_stdout: @sva_future_reject_late.expected
*/
module top;
  bit g, c, d, b, r;
  logic a;
  logic [1:0] v;
  int t;
  global clocking @(posedge g); endclocking
  assert property (@(posedge c) sync_reject_on ($changing_gclk(v)) (b |=> b)) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic logic [7:0] trace [56] = '{
      8'b01011011, 8'b00110010, 8'b01111001, 8'b01011000, 8'b01101010, 8'b00000xz0, 8'b00101111,
      8'b01101111, 8'b01111101, 8'b0111110z, 8'b001000x1, 8'b00110000, 8'b01010001, 8'b00010101,
      8'b00001xz1, 8'b0010111z, 8'b00111011, 8'b00101110, 8'b010011z0, 8'b000001z0, 8'b010000x1,
      8'b01111100, 8'b00001111, 8'b01011z11, 8'b00101111, 8'b0010111x, 8'b00000001, 8'b00111111,
      8'b0011110z, 8'b0110100x, 8'b00111x11, 8'b001000z0, 8'b0010100x, 8'b00111111, 8'b0010100x,
      8'b0111111z, 8'b01110000, 8'b001000x0, 8'b01101110, 8'b0011110x, 8'b00111000, 8'b00011100,
      8'b00111000, 8'b01000001, 8'b01001111, 8'b00111000, 8'b01101000, 8'b01111110, 8'b01100xz1,
      8'b01111100, 8'b00000x11, 8'b000110z0, 8'b00001001, 8'b000001x0, 8'b00101010, 8'b00101z0z};
    {b, a, v} = trace[0][3:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][7];
      if (i + 1 < $size(trace)) {b, a, v} <= trace[i + 1][3:0];
      g = trace[i][6]; c <= trace[i][5]; #0 d = trace[i][4];
      #5 {g, c, d} = 0;
    end
  end
endmodule
