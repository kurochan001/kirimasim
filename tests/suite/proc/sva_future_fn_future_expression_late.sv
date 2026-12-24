/*
:name: sva_future_fn_future_expression_late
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
:expected_stdout: @sva_future_fn_future_expression_late.expected
*/
module top;
  bit g, c, d, b, r;
  logic a;
  logic [1:0] v;
  int t;
  global clocking @(posedge g); endclocking
  assert property (@(posedge c) b |-> $future_gclk(a ^ b)) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic logic [7:0] trace [56] = '{
      8'b00100000, 8'b001011z1, 8'b00101z01, 8'b0101111x, 8'b01010000, 8'b001111xx, 8'b00110z0z,
      8'b0011101z, 8'b0011101x, 8'b0001111z, 8'b01001x00, 8'b0011001x, 8'b01111010, 8'b01101011,
      8'b00110101, 8'b001001z1, 8'b010101x1, 8'b010011xx, 8'b0000100z, 8'b00101010, 8'b01000011,
      8'b00111010, 8'b0110001z, 8'b00111010, 8'b00101001, 8'b01101100, 8'b01111101, 8'b00011x01,
      8'b01100110, 8'b01011001, 8'b00011111, 8'b0010101z, 8'b01111110, 8'b00101000, 8'b0011001x,
      8'b00011010, 8'b01011101, 8'b01111000, 8'b00101100, 8'b00111z11, 8'b01101110, 8'b00110zx0,
      8'b00111101, 8'b01110100, 8'b00101100, 8'b01001011, 8'b00001001, 8'b0111100x, 8'b00011101,
      8'b01111z11, 8'b00101z00, 8'b0001100z, 8'b01101x11, 8'b00011z01, 8'b00100000, 8'b00101xx0};
    {b, a, v} = trace[0][3:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][7];
      if (i + 1 < $size(trace)) {b, a, v} <= trace[i + 1][3:0];
      g = trace[i][6]; c <= trace[i][5]; #0 d = trace[i][4];
      #5 {g, c, d} = 0;
    end
  end
endmodule
