/*
:name: sva_future_cover_late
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
:expected_stdout: @sva_future_cover_late.expected
*/
module top;
  bit g, c, d, b, r;
  logic a;
  logic [1:0] v;
  int t;
  global clocking @(posedge g); endclocking
  cover property (@(posedge c) b ##1 $changing_gclk(v)) $display("%0d pass", t);
  initial begin
    automatic logic [7:0] trace [56] = '{
      8'b01011111, 8'b01010001, 8'b00101100, 8'b0010110x, 8'b00101010, 8'b00101101, 8'b01000100,
      8'b01001011, 8'b001111x0, 8'b01111010, 8'b011110z0, 8'b001110z1, 8'b00001111, 8'b000011zz,
      8'b01110x11, 8'b01101100, 8'b00011001, 8'b01111z0z, 8'b0000101z, 8'b01111011, 8'b00001011,
      8'b0101110z, 8'b01110001, 8'b00110001, 8'b011010x1, 8'b01101001, 8'b01011z00, 8'b011101z1,
      8'b01101100, 8'b01111z10, 8'b000011z0, 8'b01011101, 8'b00101101, 8'b010000zx, 8'b01011010,
      8'b0100011x, 8'b00011x11, 8'b01100011, 8'b01110010, 8'b00011001, 8'b01110111, 8'b01101000,
      8'b00110011, 8'b00001101, 8'b00001011, 8'b001110x1, 8'b01011z00, 8'b00110z11, 8'b00010010,
      8'b01100110, 8'b01111110, 8'b01100x00, 8'b00000100, 8'b000010x0, 8'b00100000, 8'b00101001};
    {b, a, v} = trace[0][3:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][7];
      if (i + 1 < $size(trace)) {b, a, v} <= trace[i + 1][3:0];
      g = trace[i][6]; c <= trace[i][5]; #0 d = trace[i][4];
      #5 {g, c, d} = 0;
    end
  end
endmodule
