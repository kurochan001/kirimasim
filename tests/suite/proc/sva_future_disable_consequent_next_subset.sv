/*
:name: sva_future_disable_consequent_next_subset
:description: a disable condition between the ticks, against the Annex F oracle
:tags: proc assert
:type: simulation
:lrm: 1800-2023 14.14 16.9.4 F.5
:oracle: spec
:spec_check: ai
:fourstate: yes
:nondeterministic: no
:generator: gen_sva_future_matrix.py@1
:top_module: top
:expected_stdout: @sva_future_disable_consequent_next_subset.expected
*/
module top;
  bit g, c, d, b, r;
  logic a;
  logic [1:0] v;
  int t;
  global clocking @(posedge g); endclocking
  assert property (@(posedge c) disable iff (r) b |=> $changing_gclk(v)) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic logic [7:0] trace [56] = '{
      8'b0111011x, 8'b000101z1, 8'b00010110, 8'b01010000, 8'b0111101z, 8'b01011001, 8'b01111001,
      8'b01100010, 8'b01111011, 8'b01111101, 8'b01101010, 8'b11111100, 8'b01111010, 8'b10000000,
      8'b11100010, 8'b01101011, 8'b1111101x, 8'b1101100x, 8'b00001000, 8'b01110001, 8'b01100100,
      8'b00001110, 8'b01111000, 8'b00011100, 8'b01001110, 8'b1001001x, 8'b01101110, 8'b011110zx,
      8'b01100x11, 8'b01111110, 8'b01101100, 8'b01101011, 8'b00011111, 8'b0101111z, 8'b10010011,
      8'b0111110x, 8'b00011111, 8'b01101100, 8'b01101100, 8'b01010000, 8'b01011110, 8'b01101100,
      8'b01110001, 8'b0111100x, 8'b01011111, 8'b0111101z, 8'b0000000x, 8'b01111111, 8'b010001x1,
      8'b01010111, 8'b011001x1, 8'b01111z00, 8'b000101z0, 8'b00010001, 8'b00011001, 8'b000111zx};
    {b, a, v} = trace[0][3:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][7];
      if (i + 1 < $size(trace)) {b, a, v} <= trace[i + 1][3:0];
      g = trace[i][6]; c = trace[i][5]; #0 d = trace[i][4];
      #5 {g, c, d} = 0;
    end
  end
endmodule
