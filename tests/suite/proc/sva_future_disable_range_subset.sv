/*
:name: sva_future_disable_range_subset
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
:expected_stdout: @sva_future_disable_range_subset.expected
*/
module top;
  bit g, c, d, b, r;
  logic a;
  logic [1:0] v;
  int t;
  global clocking @(posedge g); endclocking
  assert property (@(posedge c) disable iff (r) b ##[1:2] $changing_gclk(v)) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic logic [7:0] trace [56] = '{
      8'b01011111, 8'b01001010, 8'b00011111, 8'b00001111, 8'b00001010, 8'b00011111, 8'b01001001,
      8'b01100xz1, 8'b01100x0x, 8'b01010111, 8'b01001000, 8'b00011110, 8'b00001011, 8'b1110100x,
      8'b01101001, 8'b01101101, 8'b01110111, 8'b00010011, 8'b01101xx1, 8'b01101101, 8'b01101001,
      8'b0100101z, 8'b000010x0, 8'b01111010, 8'b010111x1, 8'b01010011, 8'b00000110, 8'b011010x1,
      8'b011100x0, 8'b01101110, 8'b11111001, 8'b00000111, 8'b11100110, 8'b011110x1, 8'b01010010,
      8'b00011011, 8'b011010z0, 8'b01111001, 8'b01111101, 8'b11100z01, 8'b10001111, 8'b01100110,
      8'b00001000, 8'b011010z1, 8'b11101110, 8'b11011010, 8'b00001z00, 8'b01110111, 8'b01110001,
      8'b0111100x, 8'b01001110, 8'b01001101, 8'b01111010, 8'b000110x1, 8'b00001010, 8'b00011001};
    {b, a, v} = trace[0][3:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][7];
      if (i + 1 < $size(trace)) {b, a, v} <= trace[i + 1][3:0];
      g = trace[i][6]; c = trace[i][5]; #0 d = trace[i][4];
      #5 {g, c, d} = 0;
    end
  end
endmodule
