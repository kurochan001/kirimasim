/*
:name: sva_future_strong_late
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
:expected_stdout: @sva_future_strong_late.expected
*/
module top;
  bit g, c, d, b, r;
  logic a;
  logic [1:0] v;
  int t;
  global clocking @(posedge g); endclocking
  assert property (@(posedge c) strong(b ##1 $changing_gclk(v))) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic logic [7:0] trace [56] = '{
      8'b01011010, 8'b01101111, 8'b00100011, 8'b00111101, 8'b00111011, 8'b00110101, 8'b00111011,
      8'b00100011, 8'b00011011, 8'b0000011z, 8'b00111100, 8'b01111000, 8'b00011111, 8'b01011011,
      8'b00110x10, 8'b0110111z, 8'b00001101, 8'b01011110, 8'b01101111, 8'b000011zz, 8'b011010z0,
      8'b00111xx1, 8'b00011011, 8'b01000xzx, 8'b00011010, 8'b0110111x, 8'b001010xz, 8'b00011101,
      8'b00111111, 8'b0111101z, 8'b0011001z, 8'b000100z0, 8'b01011100, 8'b000011z1, 8'b00100x11,
      8'b00111110, 8'b0000100z, 8'b00011z10, 8'b0100010x, 8'b01101111, 8'b000011x0, 8'b00111101,
      8'b01101110, 8'b00011100, 8'b00000z00, 8'b00111010, 8'b01001110, 8'b0010100z, 8'b01100xx0,
      8'b00001011, 8'b010010zz, 8'b01001000, 8'b00001110, 8'b00010110, 8'b00111110, 8'b00111000};
    {b, a, v} = trace[0][3:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][7];
      if (i + 1 < $size(trace)) {b, a, v} <= trace[i + 1][3:0];
      g = trace[i][6]; c <= trace[i][5]; #0 d = trace[i][4];
      #5 {g, c, d} = 0;
    end
  end
endmodule
