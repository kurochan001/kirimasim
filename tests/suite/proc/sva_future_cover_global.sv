/*
:name: sva_future_cover_global
:description: a cover of a function of the next global tick, against the Annex F oracle
:tags: proc assert
:type: simulation
:lrm: 1800-2023 14.14 16.9.4 F.5
:oracle: spec
:spec_check: ai
:fourstate: yes
:nondeterministic: no
:generator: gen_sva_future_matrix.py@1
:top_module: top
:expected_stdout: @sva_future_cover_global.expected
*/
module top;
  bit g, c, d, b, r;
  logic a;
  logic [1:0] v;
  int t;
  global clocking @(posedge g); endclocking
  cover property (@$global_clock b ##1 $changing_gclk(v)) $display("%0d pass", t);
  initial begin
    automatic logic [7:0] trace [56] = '{
      8'b00001110, 8'b01101110, 8'b011011z1, 8'b01111100, 8'b01100101, 8'b011011z0, 8'b011110x1,
      8'b01100110, 8'b000111z0, 8'b011100x0, 8'b0111110x, 8'b011001x0, 8'b011011x1, 8'b00011x00,
      8'b0111010z, 8'b01110x11, 8'b011111z1, 8'b01100011, 8'b01110zx0, 8'b0111101z, 8'b00001000,
      8'b011011x1, 8'b00001z10, 8'b0110100z, 8'b01111111, 8'b01101011, 8'b0001111x, 8'b01110011,
      8'b01111110, 8'b00000001, 8'b011011x0, 8'b011110z0, 8'b01111011, 8'b00001010, 8'b00011001,
      8'b00001z10, 8'b01101110, 8'b00011100, 8'b0110111x, 8'b01110111, 8'b01101001, 8'b01101z10,
      8'b00001000, 8'b00010111, 8'b01111000, 8'b000111z0, 8'b01111000, 8'b011000zz, 8'b01111000,
      8'b01101011, 8'b00000100, 8'b01111010, 8'b01111111, 8'b01101z01, 8'b01111100, 8'b00010000};
    {b, a, v} = trace[0][3:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][7];
      if (i + 1 < $size(trace)) {b, a, v} <= trace[i + 1][3:0];
      g = trace[i][6]; c = trace[i][5]; #0 d = trace[i][4];
      #5 {g, c, d} = 0;
    end
  end
endmodule
