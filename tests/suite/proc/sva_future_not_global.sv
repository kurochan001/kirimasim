/*
:name: sva_future_not_global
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
:expected_stdout: @sva_future_not_global.expected
*/
module top;
  bit g, c, d, b, r;
  logic a;
  logic [1:0] v;
  int t;
  global clocking @(posedge g); endclocking
  assert property (@$global_clock not (b ##1 $changing_gclk(v))) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic logic [7:0] trace [56] = '{
      8'b01101101, 8'b00010000, 8'b011011z1, 8'b01110011, 8'b00001111, 8'b0110011z, 8'b01111010,
      8'b01101010, 8'b01110z10, 8'b01110110, 8'b01111xx1, 8'b01101x0z, 8'b011100x1, 8'b00011x0z,
      8'b01111110, 8'b000000z0, 8'b01101101, 8'b01111101, 8'b0110010z, 8'b000011x1, 8'b00011010,
      8'b01100001, 8'b01110x00, 8'b011010zz, 8'b00011001, 8'b0000111z, 8'b011011x1, 8'b01101100,
      8'b01110110, 8'b01111000, 8'b01111010, 8'b000010x1, 8'b01111101, 8'b01111xz0, 8'b00010zx0,
      8'b00011011, 8'b01101111, 8'b01101z11, 8'b01111010, 8'b01100000, 8'b011011xx, 8'b01111000,
      8'b00011zz0, 8'b01100xz0, 8'b01110011, 8'b01101001, 8'b011010xx, 8'b01110x11, 8'b000111z1,
      8'b01110111, 8'b01111z11, 8'b01101111, 8'b00011z01, 8'b0111110x, 8'b01111x11, 8'b01111110};
    {b, a, v} = trace[0][3:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][7];
      if (i + 1 < $size(trace)) {b, a, v} <= trace[i + 1][3:0];
      g = trace[i][6]; c = trace[i][5]; #0 d = trace[i][4];
      #5 {g, c, d} = 0;
    end
  end
endmodule
