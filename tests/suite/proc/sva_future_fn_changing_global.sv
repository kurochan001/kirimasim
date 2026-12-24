/*
:name: sva_future_fn_changing_global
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
:expected_stdout: @sva_future_fn_changing_global.expected
*/
module top;
  bit g, c, d, b, r;
  logic a;
  logic [1:0] v;
  int t;
  global clocking @(posedge g); endclocking
  assert property (@$global_clock b |-> $changing_gclk(a)) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic logic [7:0] trace [56] = '{
      8'b01101000, 8'b011111x0, 8'b0111010z, 8'b00001001, 8'b011011x1, 8'b01111000, 8'b01111100,
      8'b01101001, 8'b00010010, 8'b00001000, 8'b0110101z, 8'b01101000, 8'b00000x0x, 8'b00010001,
      8'b01101x00, 8'b01100z10, 8'b01111001, 8'b01111011, 8'b01111100, 8'b00001011, 8'b01101x01,
      8'b01100100, 8'b00011001, 8'b01111z10, 8'b01111011, 8'b011010z0, 8'b01111100, 8'b011011z1,
      8'b01111000, 8'b011011x0, 8'b00000101, 8'b01101010, 8'b01101001, 8'b0110110x, 8'b01111010,
      8'b00000010, 8'b01111000, 8'b011100z1, 8'b01111111, 8'b0001101x, 8'b01111100, 8'b00000100,
      8'b01111000, 8'b01101110, 8'b01111z11, 8'b01111zxx, 8'b0111111x, 8'b0000011z, 8'b011101z0,
      8'b01100z10, 8'b01101xx0, 8'b00011110, 8'b000010z1, 8'b011101x1, 8'b01101x00, 8'b0111000z};
    {b, a, v} = trace[0][3:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][7];
      if (i + 1 < $size(trace)) {b, a, v} <= trace[i + 1][3:0];
      g = trace[i][6]; c = trace[i][5]; #0 d = trace[i][4];
      #5 {g, c, d} = 0;
    end
  end
endmodule
