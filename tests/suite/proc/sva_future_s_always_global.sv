/*
:name: sva_future_s_always_global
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
:expected_stdout: @sva_future_s_always_global.expected
*/
module top;
  bit g, c, d, b, r;
  logic a;
  logic [1:0] v;
  int t;
  global clocking @(posedge g); endclocking
  assert property (@$global_clock s_always [0:1] ($changing_gclk(v) || $future_gclk(b))) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic logic [7:0] trace [56] = '{
      8'b01101111, 8'b01110011, 8'b01111001, 8'b01110010, 8'b01110z00, 8'b0111101x, 8'b0110001x,
      8'b01100z10, 8'b00000111, 8'b00000011, 8'b0110000x, 8'b00001100, 8'b01100100, 8'b00011z10,
      8'b011010x0, 8'b000010z1, 8'b01100111, 8'b01110101, 8'b011100xx, 8'b01111111, 8'b01111001,
      8'b011010xx, 8'b01111000, 8'b0110100z, 8'b00011110, 8'b01111000, 8'b01111x10, 8'b01111z00,
      8'b0111011z, 8'b000100z0, 8'b01110111, 8'b0111011x, 8'b01101010, 8'b0110100x, 8'b0111010z,
      8'b0110010z, 8'b01100z0z, 8'b00000101, 8'b011101x1, 8'b0110001x, 8'b01100110, 8'b01101011,
      8'b01111111, 8'b01111101, 8'b0111111x, 8'b01111zx0, 8'b01100110, 8'b01111010, 8'b01110111,
      8'b01100100, 8'b011001x1, 8'b01101010, 8'b01111010, 8'b01111010, 8'b01101100, 8'b00011011};
    {b, a, v} = trace[0][3:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][7];
      if (i + 1 < $size(trace)) {b, a, v} <= trace[i + 1][3:0];
      g = trace[i][6]; c = trace[i][5]; #0 d = trace[i][4];
      #5 {g, c, d} = 0;
    end
  end
endmodule
