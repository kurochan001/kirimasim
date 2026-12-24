/*
:name: sva_future_fn_steady_vector_late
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
:expected_stdout: @sva_future_fn_steady_vector_late.expected
*/
module top;
  bit g, c, d, b, r;
  logic a;
  logic [1:0] v;
  int t;
  global clocking @(posedge g); endclocking
  assert property (@(posedge c) b |-> $steady_gclk(v)) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic logic [7:0] trace [56] = '{
      8'b00110101, 8'b01001110, 8'b01111111, 8'b01110110, 8'b011101z1, 8'b00101010, 8'b00101z11,
      8'b01101110, 8'b01101101, 8'b00011100, 8'b01100x0x, 8'b011110z1, 8'b01000000, 8'b001111z1,
      8'b0110101x, 8'b01101110, 8'b010110x1, 8'b00111000, 8'b010100x0, 8'b00110011, 8'b01011110,
      8'b00100010, 8'b01101100, 8'b01101110, 8'b00111101, 8'b01111z01, 8'b00001101, 8'b00111xx0,
      8'b01111xz0, 8'b00101z10, 8'b01110001, 8'b001111z0, 8'b0010101x, 8'b001110x1, 8'b001110z0,
      8'b00111z01, 8'b01111001, 8'b00110101, 8'b00110100, 8'b01101011, 8'b01001x1x, 8'b01010001,
      8'b01011zx1, 8'b00001001, 8'b001000x1, 8'b00101101, 8'b010100x1, 8'b01111000, 8'b00111100,
      8'b00101101, 8'b000111z1, 8'b01010010, 8'b0110001z, 8'b00011110, 8'b00101010, 8'b0010000x};
    {b, a, v} = trace[0][3:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][7];
      if (i + 1 < $size(trace)) {b, a, v} <= trace[i + 1][3:0];
      g = trace[i][6]; c <= trace[i][5]; #0 d = trace[i][4];
      #5 {g, c, d} = 0;
    end
  end
endmodule
