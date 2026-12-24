/*
:name: sva_future_consequent_next_late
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
:expected_stdout: @sva_future_consequent_next_late.expected
*/
module top;
  bit g, c, d, b, r;
  logic a;
  logic [1:0] v;
  int t;
  global clocking @(posedge g); endclocking
  assert property (@(posedge c) b |=> $changing_gclk(v)) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic logic [7:0] trace [56] = '{
      8'b00111110, 8'b00000010, 8'b01111001, 8'b00101111, 8'b010101x0, 8'b01111x11, 8'b01110000,
      8'b01101010, 8'b00011001, 8'b01111111, 8'b010110x0, 8'b00101111, 8'b01101001, 8'b00010001,
      8'b01000z10, 8'b011111z0, 8'b011011z0, 8'b01001001, 8'b01111x11, 8'b01001z10, 8'b00111000,
      8'b00111x11, 8'b01101011, 8'b01001110, 8'b00101011, 8'b01010011, 8'b00010111, 8'b01101001,
      8'b01011111, 8'b01100010, 8'b00001110, 8'b00111101, 8'b011100z0, 8'b011110x0, 8'b010101z1,
      8'b01011x01, 8'b0100000x, 8'b01010z00, 8'b00111z11, 8'b01111100, 8'b01000111, 8'b0101101x,
      8'b00001011, 8'b00011z10, 8'b01111x00, 8'b001011x0, 8'b0010100z, 8'b01111000, 8'b00101x00,
      8'b01001x00, 8'b01001101, 8'b00101000, 8'b01101110, 8'b0000100x, 8'b00110101, 8'b001010z0};
    {b, a, v} = trace[0][3:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][7];
      if (i + 1 < $size(trace)) {b, a, v} <= trace[i + 1][3:0];
      g = trace[i][6]; c <= trace[i][5]; #0 d = trace[i][4];
      #5 {g, c, d} = 0;
    end
  end
endmodule
