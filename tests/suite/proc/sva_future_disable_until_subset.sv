/*
:name: sva_future_disable_until_subset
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
:expected_stdout: @sva_future_disable_until_subset.expected
*/
module top;
  bit g, c, d, b, r;
  logic a;
  logic [1:0] v;
  int t;
  global clocking @(posedge g); endclocking
  assert property (@(posedge c) disable iff (r) b s_until $changing_gclk(v)) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic logic [7:0] trace [56] = '{
      8'b00001z00, 8'b01101011, 8'b01001001, 8'b00011x01, 8'b01111000, 8'b01101x01, 8'b10011101,
      8'b011011z1, 8'b110000x1, 8'b01101101, 8'b0110001z, 8'b01001110, 8'b11010011, 8'b00011111,
      8'b01101100, 8'b01101x00, 8'b01100111, 8'b01111001, 8'b11111110, 8'b1111001z, 8'b11011111,
      8'b01000x1z, 8'b11111010, 8'b011111zz, 8'b01100011, 8'b010011z0, 8'b00010011, 8'b01110111,
      8'b0000100x, 8'b01010111, 8'b011100x1, 8'b0110110x, 8'b00010011, 8'b00001001, 8'b00000110,
      8'b01010100, 8'b01111x00, 8'b01010001, 8'b0101000x, 8'b01110101, 8'b011110xz, 8'b0000011z,
      8'b01101110, 8'b00011010, 8'b01111001, 8'b01100010, 8'b01001000, 8'b01101101, 8'b01100z1z,
      8'b01101000, 8'b00000110, 8'b010110x0, 8'b0000101z, 8'b00011011, 8'b000010zx, 8'b000111x0};
    {b, a, v} = trace[0][3:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][7];
      if (i + 1 < $size(trace)) {b, a, v} <= trace[i + 1][3:0];
      g = trace[i][6]; c = trace[i][5]; #0 d = trace[i][4];
      #5 {g, c, d} = 0;
    end
  end
endmodule
