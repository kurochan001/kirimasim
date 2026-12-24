/*
:name: sva_future_fn_future_now_global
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
:expected_stdout: @sva_future_fn_future_now_global.expected
*/
module top;
  bit g, c, d, b, r;
  logic a;
  logic [1:0] v;
  int t;
  global clocking @(posedge g); endclocking
  assert property (@$global_clock b |-> $future_gclk(a) && !$sampled(a)) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic logic [7:0] trace [56] = '{
      8'b01101011, 8'b00011001, 8'b00001100, 8'b01101100, 8'b01111100, 8'b00000100, 8'b01100100,
      8'b00011100, 8'b011111x0, 8'b000100x1, 8'b0111010z, 8'b00011110, 8'b01100000, 8'b01101100,
      8'b00001x11, 8'b01101110, 8'b0111111x, 8'b01101100, 8'b01110111, 8'b01110001, 8'b00011010,
      8'b00001011, 8'b01110000, 8'b0000101z, 8'b01100101, 8'b01100010, 8'b00011011, 8'b01100010,
      8'b0111001x, 8'b01110110, 8'b01111zx1, 8'b01101010, 8'b00001111, 8'b0001100x, 8'b00011010,
      8'b011010x1, 8'b00001x01, 8'b01100011, 8'b00001100, 8'b01111010, 8'b01110110, 8'b011100x0,
      8'b00011z0z, 8'b0110100z, 8'b00001x11, 8'b01111011, 8'b000110z0, 8'b01101000, 8'b011001x1,
      8'b000010x1, 8'b0110111x, 8'b00000011, 8'b00011001, 8'b01101001, 8'b01101111, 8'b00001000};
    {b, a, v} = trace[0][3:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][7];
      if (i + 1 < $size(trace)) {b, a, v} <= trace[i + 1][3:0];
      g = trace[i][6]; c = trace[i][5]; #0 d = trace[i][4];
      #5 {g, c, d} = 0;
    end
  end
endmodule
