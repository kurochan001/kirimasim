/*
:name: sva_future_fn_future_late
:description: a function of the next global tick, against the Annex F oracle
:tags: proc assert
:type: simulation
:lrm: 1800-2023 14.14 16.9.4 F.5
:oracle: spec
:spec_check: ai
:fourstate: yes
:nondeterministic: no
:generator: gen_sva_future_matrix.py@1
:top_module: top
:expected_stdout: @sva_future_fn_future_late.expected
*/
module top;
  bit g, c, d, b, r;
  logic a;
  logic [1:0] v;
  int t;
  global clocking @(posedge g); endclocking
  assert property (@(posedge c) b |-> $future_gclk(a)) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic logic [7:0] trace [56] = '{
      8'b01011110, 8'b00101110, 8'b00001zz1, 8'b010010z0, 8'b00110z11, 8'b00111xzx, 8'b011010z0,
      8'b00101x00, 8'b01110x0x, 8'b0101100x, 8'b01101100, 8'b01101010, 8'b01011010, 8'b001011z0,
      8'b00111001, 8'b01110100, 8'b0111111z, 8'b01011101, 8'b00110x10, 8'b00101100, 8'b00110001,
      8'b00010z10, 8'b01001010, 8'b01001xx0, 8'b0000110x, 8'b00011011, 8'b0010010z, 8'b01101010,
      8'b011001z0, 8'b0011011z, 8'b01101x0z, 8'b01100000, 8'b001101z0, 8'b001001x0, 8'b00110x10,
      8'b01101zx1, 8'b00101x01, 8'b001111x1, 8'b01101111, 8'b01001010, 8'b00111000, 8'b01111101,
      8'b00101101, 8'b010011z0, 8'b0110111z, 8'b01001110, 8'b00000010, 8'b01001100, 8'b01000001,
      8'b0011101z, 8'b00011zx0, 8'b00101110, 8'b01000000, 8'b000010z1, 8'b001111z1, 8'b00111x10};
    {b, a, v} = trace[0][3:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][7];
      if (i + 1 < $size(trace)) {b, a, v} <= trace[i + 1][3:0];
      g = trace[i][6]; c <= trace[i][5]; #0 d = trace[i][4];
      #5 {g, c, d} = 0;
    end
  end
endmodule
