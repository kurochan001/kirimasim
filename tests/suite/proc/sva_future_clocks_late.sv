/*
:name: sva_future_clocks_late
:description: a function of the next global tick on another clock, against the Annex F oracle
:tags: proc assert
:type: simulation
:lrm: 1800-2023 14.14 16.9.4 F.5
:oracle: spec
:spec_check: ai
:fourstate: yes
:nondeterministic: no
:generator: gen_sva_future_matrix.py@1
:top_module: top
:expected_stdout: @sva_future_clocks_late.expected
*/
module top;
  bit g, c, d, b, r;
  logic a;
  logic [1:0] v;
  int t;
  global clocking @(posedge g); endclocking
  assert property (@(posedge c) b |=> @(posedge d) $changing_gclk(v)) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic logic [7:0] trace [56] = '{
      8'b01101001, 8'b00001001, 8'b00001101, 8'b01010z00, 8'b00111000, 8'b0110101x, 8'b00101111,
      8'b01101zz1, 8'b01111101, 8'b00111111, 8'b00010011, 8'b01111x01, 8'b01001000, 8'b0110000x,
      8'b00011000, 8'b00101100, 8'b0111100x, 8'b00100110, 8'b010100x1, 8'b00101z10, 8'b0110110z,
      8'b00101100, 8'b0010101z, 8'b01101011, 8'b00111z11, 8'b01100100, 8'b00011111, 8'b01100100,
      8'b00111001, 8'b0110101z, 8'b01011011, 8'b00110011, 8'b001111z1, 8'b011010z1, 8'b00011010,
      8'b0000110z, 8'b0110110x, 8'b01101101, 8'b01011111, 8'b010011z1, 8'b00011010, 8'b01001010,
      8'b0100001z, 8'b0111110x, 8'b01001111, 8'b01010100, 8'b01110001, 8'b0011100x, 8'b00111111,
      8'b000000x1, 8'b011110x1, 8'b00011110, 8'b010101x0, 8'b00000110, 8'b0011110z, 8'b00111000};
    {b, a, v} = trace[0][3:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][7];
      if (i + 1 < $size(trace)) {b, a, v} <= trace[i + 1][3:0];
      g = trace[i][6]; c <= trace[i][5]; #0 d = trace[i][4];
      #5 {g, c, d} = 0;
    end
  end
endmodule
