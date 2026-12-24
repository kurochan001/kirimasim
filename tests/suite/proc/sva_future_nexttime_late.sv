/*
:name: sva_future_nexttime_late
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
:expected_stdout: @sva_future_nexttime_late.expected
*/
module top;
  bit g, c, d, b, r;
  logic a;
  logic [1:0] v;
  int t;
  global clocking @(posedge g); endclocking
  assert property (@(posedge c) nexttime $changing_gclk(v)) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic logic [7:0] trace [56] = '{
      8'b01111z10, 8'b01001111, 8'b01001101, 8'b011010x0, 8'b011110x0, 8'b00001z11, 8'b01111100,
      8'b00101001, 8'b00011000, 8'b00001011, 8'b01001011, 8'b000001x0, 8'b01000011, 8'b01101001,
      8'b00101011, 8'b01011001, 8'b00011110, 8'b01001011, 8'b000101x1, 8'b001011xz, 8'b00111111,
      8'b00101110, 8'b00111x10, 8'b01100z10, 8'b00111x1x, 8'b01011110, 8'b01010111, 8'b01001z00,
      8'b011010z1, 8'b00101111, 8'b01111100, 8'b00101010, 8'b01010001, 8'b00000100, 8'b01111111,
      8'b01101z01, 8'b00100z01, 8'b010110zx, 8'b00111101, 8'b01111110, 8'b01011001, 8'b001110zx,
      8'b00000101, 8'b01011000, 8'b00011101, 8'b00011001, 8'b01111111, 8'b01111001, 8'b010110x1,
      8'b01011111, 8'b01101001, 8'b00100110, 8'b01001100, 8'b000010x1, 8'b00111110, 8'b0010010z};
    {b, a, v} = trace[0][3:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][7];
      if (i + 1 < $size(trace)) {b, a, v} <= trace[i + 1][3:0];
      g = trace[i][6]; c <= trace[i][5]; #0 d = trace[i][4];
      #5 {g, c, d} = 0;
    end
  end
endmodule
