/*
:name: sva_future_or_late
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
:expected_stdout: @sva_future_or_late.expected
*/
module top;
  bit g, c, d, b, r;
  logic a;
  logic [1:0] v;
  int t;
  global clocking @(posedge g); endclocking
  assert property (@(posedge c) (b |=> $changing_gclk(v)) or (a |-> $future_gclk(b))) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic logic [7:0] trace [56] = '{
      8'b00101x10, 8'b01011000, 8'b00111z1z, 8'b00001010, 8'b0100010x, 8'b01111000, 8'b01101011,
      8'b01111010, 8'b01010001, 8'b00110010, 8'b01100111, 8'b00101010, 8'b01001100, 8'b01101z11,
      8'b01001010, 8'b01111z01, 8'b01100001, 8'b01100100, 8'b001110z1, 8'b01100101, 8'b010000z0,
      8'b01111001, 8'b011001z0, 8'b01100x10, 8'b01111011, 8'b01111110, 8'b01101001, 8'b00101100,
      8'b0101001x, 8'b0110111z, 8'b00010110, 8'b00101001, 8'b0010001x, 8'b00000101, 8'b00000000,
      8'b01111z10, 8'b0101000z, 8'b01100010, 8'b01111001, 8'b00101111, 8'b001111z0, 8'b01111z11,
      8'b0111110z, 8'b01001z10, 8'b00111111, 8'b01101001, 8'b001010x0, 8'b00111001, 8'b01101x11,
      8'b00000z11, 8'b01011011, 8'b00000x11, 8'b0001111x, 8'b00011xz1, 8'b00101000, 8'b001010zx};
    {b, a, v} = trace[0][3:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][7];
      if (i + 1 < $size(trace)) {b, a, v} <= trace[i + 1][3:0];
      g = trace[i][6]; c <= trace[i][5]; #0 d = trace[i][4];
      #5 {g, c, d} = 0;
    end
  end
endmodule
