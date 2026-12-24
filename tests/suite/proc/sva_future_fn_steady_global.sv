/*
:name: sva_future_fn_steady_global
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
:expected_stdout: @sva_future_fn_steady_global.expected
*/
module top;
  bit g, c, d, b, r;
  logic a;
  logic [1:0] v;
  int t;
  global clocking @(posedge g); endclocking
  assert property (@$global_clock b |-> $steady_gclk(a)) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic logic [7:0] trace [56] = '{
      8'b01111001, 8'b00011110, 8'b011010x0, 8'b0110100z, 8'b00001xxz, 8'b011011zx, 8'b01101z00,
      8'b01100010, 8'b01111010, 8'b011110xz, 8'b01111x11, 8'b01110010, 8'b01111000, 8'b0001100x,
      8'b000010x0, 8'b01110001, 8'b00011100, 8'b011100z0, 8'b01110011, 8'b01100011, 8'b01101001,
      8'b01101001, 8'b01101011, 8'b01110100, 8'b01100000, 8'b0001100z, 8'b011111z0, 8'b01111010,
      8'b01111000, 8'b01111110, 8'b01111111, 8'b01111100, 8'b01101z0x, 8'b01111100, 8'b01110010,
      8'b01110111, 8'b011000z0, 8'b01101100, 8'b01110000, 8'b01111x0z, 8'b0111100x, 8'b011110z1,
      8'b01101010, 8'b0111111x, 8'b011000z0, 8'b00000100, 8'b01111110, 8'b0111011x, 8'b01100111,
      8'b00001100, 8'b00001011, 8'b01101x10, 8'b01100x00, 8'b00000010, 8'b01111000, 8'b01101111};
    {b, a, v} = trace[0][3:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][7];
      if (i + 1 < $size(trace)) {b, a, v} <= trace[i + 1][3:0];
      g = trace[i][6]; c = trace[i][5]; #0 d = trace[i][4];
      #5 {g, c, d} = 0;
    end
  end
endmodule
