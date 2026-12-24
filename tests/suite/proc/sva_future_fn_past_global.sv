/*
:name: sva_future_fn_past_global
:description: a function of the next global tick, against the Annex F oracle
:tags: proc assert
:type: simulation
:lrm: 1800-2023 14.14 16.9.4 F.5
:oracle: spec
:spec_check: ai
:fourstate: yes
:nondeterministic: no
:generator: gen_sva_future_matrix.py@1
:top_module: top
:expected_stdout: @sva_future_fn_past_global.expected
*/
module top;
  bit g, c, d, b, r;
  logic a;
  logic [1:0] v;
  int t;
  global clocking @(posedge g); endclocking
  assert property (@$global_clock b |-> $past(a) === $future_gclk(a)) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic logic [7:0] trace [56] = '{
      8'b0111000z, 8'b01111100, 8'b01101101, 8'b0111110z, 8'b0110100z, 8'b011000x0, 8'b01100111,
      8'b00000110, 8'b01101101, 8'b01101111, 8'b000100x1, 8'b01111001, 8'b01101101, 8'b0000011x,
      8'b00011011, 8'b01100010, 8'b00010010, 8'b011010x1, 8'b01111010, 8'b00011010, 8'b01111x00,
      8'b00000000, 8'b00011101, 8'b00011110, 8'b01100010, 8'b01111x0x, 8'b011010z0, 8'b01110110,
      8'b01111101, 8'b01111z10, 8'b01101111, 8'b01101x00, 8'b00001z1x, 8'b0000111z, 8'b01101011,
      8'b01110011, 8'b01101101, 8'b00001100, 8'b01111x11, 8'b01111011, 8'b01110111, 8'b01100011,
      8'b011101z0, 8'b01111101, 8'b011010z1, 8'b01101111, 8'b01101111, 8'b011111z1, 8'b01100zx0,
      8'b00001111, 8'b0111100z, 8'b01101011, 8'b01100010, 8'b000111z1, 8'b01100011, 8'b01111100};
    {b, a, v} = trace[0][3:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][7];
      if (i + 1 < $size(trace)) {b, a, v} <= trace[i + 1][3:0];
      g = trace[i][6]; c = trace[i][5]; #0 d = trace[i][4];
      #5 {g, c, d} = 0;
    end
  end
endmodule
