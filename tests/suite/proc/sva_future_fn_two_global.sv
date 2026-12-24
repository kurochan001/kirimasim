/*
:name: sva_future_fn_two_global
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
:expected_stdout: @sva_future_fn_two_global.expected
*/
module top;
  bit g, c, d, b, r;
  logic a;
  logic [1:0] v;
  int t;
  global clocking @(posedge g); endclocking
  assert property (@$global_clock b |-> $future_gclk(a) !== a || $steady_gclk(v)) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic logic [7:0] trace [56] = '{
      8'b00000z01, 8'b011011x0, 8'b01111100, 8'b01111110, 8'b01101100, 8'b0110001x, 8'b0110001z,
      8'b01111zz0, 8'b00001101, 8'b01101z10, 8'b00001010, 8'b00001000, 8'b01101001, 8'b000000x1,
      8'b0110001z, 8'b01110z01, 8'b011110z1, 8'b01100zx1, 8'b01110010, 8'b00001010, 8'b01100101,
      8'b0111000z, 8'b00001z11, 8'b01111011, 8'b01101001, 8'b01111001, 8'b01101010, 8'b01110010,
      8'b00010x11, 8'b01111010, 8'b01101001, 8'b01101111, 8'b01110010, 8'b01111001, 8'b01110110,
      8'b011110x1, 8'b01100zz1, 8'b01110000, 8'b00000100, 8'b00011001, 8'b00000x1z, 8'b0111101z,
      8'b01100111, 8'b011110x1, 8'b000111z0, 8'b01111111, 8'b01101000, 8'b011011z0, 8'b0110111z,
      8'b01111100, 8'b00011011, 8'b01101x00, 8'b011110xz, 8'b01111100, 8'b0111111z, 8'b00010011};
    {b, a, v} = trace[0][3:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][7];
      if (i + 1 < $size(trace)) {b, a, v} <= trace[i + 1][3:0];
      g = trace[i][6]; c = trace[i][5]; #0 d = trace[i][4];
      #5 {g, c, d} = 0;
    end
  end
endmodule
