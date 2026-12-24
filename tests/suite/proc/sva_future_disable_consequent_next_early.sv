/*
:name: sva_future_disable_consequent_next_early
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
:expected_stdout: @sva_future_disable_consequent_next_early.expected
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
      8'b0001111z, 8'b01101010, 8'b00111z01, 8'b01001000, 8'b01011000, 8'b001000zz, 8'b00101100,
      8'b01010110, 8'b00001010, 8'b01001001, 8'b101110z0, 8'b00111x0x, 8'b01100xz0, 8'b001110xz,
      8'b01100xx1, 8'b00000111, 8'b01101101, 8'b0011100x, 8'b00010010, 8'b10100010, 8'b01001zz0,
      8'b01110001, 8'b10110x00, 8'b01111x10, 8'b01001010, 8'b0110110x, 8'b11000000, 8'b01001000,
      8'b010101x1, 8'b0001011z, 8'b01111100, 8'b000101z0, 8'b01111001, 8'b001001x0, 8'b00100011,
      8'b01101z00, 8'b00011011, 8'b00001010, 8'b000010z1, 8'b000110z1, 8'b000110x1, 8'b01111z11,
      8'b10001100, 8'b00011101, 8'b11110110, 8'b01101zz1, 8'b00011x01, 8'b0111001z, 8'b0010111x,
      8'b11101010, 8'b00101xzx, 8'b010101x0, 8'b01001101, 8'b00011100, 8'b00101000, 8'b00110101};
    {b, a, v} = trace[0][3:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][7];
      if (i + 1 < $size(trace)) {b, a, v} <= trace[i + 1][3:0];
      c = trace[i][5]; g <= trace[i][6]; #0 d = trace[i][4];
      #5 {g, c, d} = 0;
    end
  end
endmodule
