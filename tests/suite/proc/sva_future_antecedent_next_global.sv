/*
:name: sva_future_antecedent_next_global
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
:expected_stdout: @sva_future_antecedent_next_global.expected
*/
module top;
  bit g, c, d, b, r;
  logic a;
  logic [1:0] v;
  int t;
  global clocking @(posedge g); endclocking
  assert property (@$global_clock b ##1 $changing_gclk(v) |=> a) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic logic [7:0] trace [56] = '{
      8'b01110z10, 8'b00000z0x, 8'b00011x10, 8'b01101011, 8'b00001001, 8'b01101x0x, 8'b011011z1,
      8'b011101z1, 8'b01100101, 8'b01110001, 8'b01111xx1, 8'b0111111x, 8'b01101010, 8'b01101x01,
      8'b0110111x, 8'b011000z1, 8'b011100z1, 8'b01101001, 8'b00010101, 8'b01100100, 8'b01101111,
      8'b011101z0, 8'b01111011, 8'b01110000, 8'b01111011, 8'b01101011, 8'b01111x11, 8'b01111z10,
      8'b00010111, 8'b01110111, 8'b01100zz1, 8'b01111101, 8'b011010x1, 8'b01111111, 8'b000101x1,
      8'b01110101, 8'b0111101x, 8'b01101101, 8'b0111100z, 8'b01111001, 8'b01101000, 8'b011110x1,
      8'b0110111z, 8'b00010110, 8'b01111111, 8'b01111111, 8'b0111100z, 8'b00011111, 8'b011011xz,
      8'b01111000, 8'b01111z00, 8'b01111110, 8'b01111100, 8'b0110101x, 8'b01111011, 8'b00011zx1};
    {b, a, v} = trace[0][3:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][7];
      if (i + 1 < $size(trace)) {b, a, v} <= trace[i + 1][3:0];
      g = trace[i][6]; c = trace[i][5]; #0 d = trace[i][4];
      #5 {g, c, d} = 0;
    end
  end
endmodule
