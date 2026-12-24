/*
:name: sva_future_local_global
:description: a local variable beside a function of the next global tick, against the Annex F oracle
:tags: proc assert
:type: simulation
:lrm: 1800-2023 14.14 16.9.4 F.5
:oracle: spec
:spec_check: ai
:fourstate: yes
:nondeterministic: no
:generator: gen_sva_future_matrix.py@1
:top_module: top
:expected_stdout: @sva_future_local_global.expected
*/
module top;
  bit g, c, d, b, r;
  logic a;
  logic [1:0] v;
  int t;
  global clocking @(posedge g); endclocking
  property l; logic [1:0] w = v; b ##1 $future_gclk(v) === w; endproperty
  assert property (@$global_clock l) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic logic [7:0] trace [56] = '{
      8'b0110110x, 8'b01101111, 8'b011010xz, 8'b01110111, 8'b01110001, 8'b0110111z, 8'b01101001,
      8'b01100x0z, 8'b0110100z, 8'b01111101, 8'b01111100, 8'b01101001, 8'b00001x10, 8'b011000x0,
      8'b01111001, 8'b01111000, 8'b011010zz, 8'b01101zz0, 8'b01111z00, 8'b000000zz, 8'b01101011,
      8'b01101010, 8'b01111z11, 8'b01100000, 8'b01101001, 8'b00011010, 8'b000010z1, 8'b01111010,
      8'b01111x00, 8'b011110z1, 8'b01111111, 8'b0110101z, 8'b00001101, 8'b01111x01, 8'b011010xx,
      8'b011000z0, 8'b01101111, 8'b00001100, 8'b00010100, 8'b00001101, 8'b01101100, 8'b000110xx,
      8'b01100001, 8'b01100001, 8'b011011z1, 8'b01101000, 8'b0111101z, 8'b01110x10, 8'b00011000,
      8'b011010x0, 8'b011010z1, 8'b01101101, 8'b01101x10, 8'b01100111, 8'b0111101x, 8'b01101011};
    {b, a, v} = trace[0][3:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][7];
      if (i + 1 < $size(trace)) {b, a, v} <= trace[i + 1][3:0];
      g = trace[i][6]; c = trace[i][5]; #0 d = trace[i][4];
      #5 {g, c, d} = 0;
    end
  end
endmodule
