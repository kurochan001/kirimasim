/*
:name: sva_future_fn_changing_vector_late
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
:expected_stdout: @sva_future_fn_changing_vector_late.expected
*/
module top;
  bit g, c, d, b, r;
  logic a;
  logic [1:0] v;
  int t;
  global clocking @(posedge g); endclocking
  assert property (@(posedge c) b |-> $changing_gclk({a, v})) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic logic [7:0] trace [56] = '{
      8'b01001010, 8'b001010z0, 8'b00111000, 8'b0001101z, 8'b0010000z, 8'b00110111, 8'b01101011,
      8'b01110111, 8'b01100010, 8'b01101010, 8'b00011001, 8'b00101000, 8'b00111110, 8'b000111x0,
      8'b001100zx, 8'b00101010, 8'b00111000, 8'b0011110x, 8'b00011zx1, 8'b0111100z, 8'b01001011,
      8'b00111010, 8'b00000101, 8'b01110001, 8'b011001zz, 8'b01101111, 8'b01110000, 8'b000111xz,
      8'b00100110, 8'b00101110, 8'b01011z11, 8'b0100000x, 8'b0001000x, 8'b00001110, 8'b01101101,
      8'b010010z1, 8'b001110x1, 8'b01111011, 8'b001100zx, 8'b001011z0, 8'b01111111, 8'b00011010,
      8'b0000111x, 8'b0101111z, 8'b00101z11, 8'b01001001, 8'b001010z0, 8'b0011000z, 8'b01000001,
      8'b00000x1z, 8'b01011111, 8'b00001010, 8'b00011101, 8'b000111z1, 8'b00111011, 8'b00101111};
    {b, a, v} = trace[0][3:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][7];
      if (i + 1 < $size(trace)) {b, a, v} <= trace[i + 1][3:0];
      g = trace[i][6]; c <= trace[i][5]; #0 d = trace[i][4];
      #5 {g, c, d} = 0;
    end
  end
endmodule
