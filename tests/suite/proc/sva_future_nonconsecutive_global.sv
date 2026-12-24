/*
:name: sva_future_nonconsecutive_global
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
:expected_stdout: @sva_future_nonconsecutive_global.expected
*/
module top;
  bit g, c, d, b, r;
  logic a;
  logic [1:0] v;
  int t;
  global clocking @(posedge g); endclocking
  assert property (@$global_clock b |=> $changing_gclk(v)[=1] ##1 b) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic logic [7:0] trace [56] = '{
      8'b01101101, 8'b01101z11, 8'b01100010, 8'b01111101, 8'b01110x1z, 8'b0111100x, 8'b01110x00,
      8'b01110101, 8'b01111001, 8'b01111x01, 8'b01101x01, 8'b01101110, 8'b01101000, 8'b00011101,
      8'b00011000, 8'b01111x00, 8'b00011100, 8'b0001110z, 8'b00010011, 8'b01111110, 8'b01100x10,
      8'b01101110, 8'b01110111, 8'b000011z0, 8'b01101z00, 8'b01100000, 8'b01101z1z, 8'b0111101x,
      8'b01101111, 8'b01101010, 8'b011011z0, 8'b011110xx, 8'b00001000, 8'b01101z11, 8'b01101010,
      8'b000000z0, 8'b00000000, 8'b01111100, 8'b0111100z, 8'b01100010, 8'b0111011z, 8'b000001z0,
      8'b011010z0, 8'b01101001, 8'b01110111, 8'b011111z1, 8'b00001110, 8'b01101101, 8'b01111110,
      8'b01111zz1, 8'b01110100, 8'b01101111, 8'b01111x0x, 8'b0110011x, 8'b01101111, 8'b01100zx1};
    {b, a, v} = trace[0][3:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][7];
      if (i + 1 < $size(trace)) {b, a, v} <= trace[i + 1][3:0];
      g = trace[i][6]; c = trace[i][5]; #0 d = trace[i][4];
      #5 {g, c, d} = 0;
    end
  end
endmodule
