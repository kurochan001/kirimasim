/*
:name: sva_future_sequence_late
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
:expected_stdout: @sva_future_sequence_late.expected
*/
module top;
  bit g, c, d, b, r;
  logic a;
  logic [1:0] v;
  int t;
  global clocking @(posedge g); endclocking
  sequence s; $changing_gclk(v) ##1 b; endsequence
  assert property (@(posedge c) s |=> a) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic logic [7:0] trace [56] = '{
      8'b0111111x, 8'b001110z1, 8'b01110000, 8'b01011110, 8'b00011000, 8'b0100110x, 8'b00111011,
      8'b0010110z, 8'b01111z10, 8'b010100z0, 8'b01111100, 8'b01001101, 8'b01111110, 8'b00010100,
      8'b00111x01, 8'b01001010, 8'b00011001, 8'b0011110z, 8'b00100100, 8'b01001x01, 8'b01101111,
      8'b01010x00, 8'b00111xx0, 8'b000000z1, 8'b01010xxx, 8'b01101010, 8'b01111000, 8'b001000z1,
      8'b01011100, 8'b0111100z, 8'b00101101, 8'b00101010, 8'b0111100x, 8'b010010z1, 8'b00110101,
      8'b0111111z, 8'b01100010, 8'b01100111, 8'b00100000, 8'b01111101, 8'b00101011, 8'b00001z10,
      8'b01011101, 8'b00101100, 8'b00010z01, 8'b01111101, 8'b00101100, 8'b00001z0z, 8'b01001010,
      8'b01111101, 8'b00101100, 8'b00111011, 8'b01100101, 8'b00011001, 8'b00111001, 8'b00110z00};
    {b, a, v} = trace[0][3:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][7];
      if (i + 1 < $size(trace)) {b, a, v} <= trace[i + 1][3:0];
      g = trace[i][6]; c <= trace[i][5]; #0 d = trace[i][4];
      #5 {g, c, d} = 0;
    end
  end
endmodule
