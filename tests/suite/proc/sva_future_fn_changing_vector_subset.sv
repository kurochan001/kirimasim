/*
:name: sva_future_fn_changing_vector_subset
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
:expected_stdout: @sva_future_fn_changing_vector_subset.expected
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
      8'b01111001, 8'b0001101x, 8'b01100z00, 8'b01011010, 8'b00000z10, 8'b01011z11, 8'b00001x0x,
      8'b01101zz0, 8'b01100110, 8'b01101101, 8'b01111z11, 8'b0101001x, 8'b011110z0, 8'b010011z0,
      8'b01100111, 8'b00010000, 8'b01011001, 8'b011101z1, 8'b01111z01, 8'b01011zxx, 8'b0100111z,
      8'b00000111, 8'b01000110, 8'b00001000, 8'b010111x0, 8'b01111z00, 8'b01000101, 8'b01110x11,
      8'b0111101x, 8'b01111z10, 8'b00001x00, 8'b01000011, 8'b01100010, 8'b01010001, 8'b01101111,
      8'b011011x1, 8'b01001110, 8'b00001x0x, 8'b01001x10, 8'b01011z0x, 8'b00010011, 8'b01111010,
      8'b00001111, 8'b01101111, 8'b01110z00, 8'b01111zz0, 8'b00011x10, 8'b00011111, 8'b01010001,
      8'b01101101, 8'b00011010, 8'b01100z0z, 8'b01111110, 8'b000010z0, 8'b00001010, 8'b00011111};
    {b, a, v} = trace[0][3:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][7];
      if (i + 1 < $size(trace)) {b, a, v} <= trace[i + 1][3:0];
      g = trace[i][6]; c = trace[i][5]; #0 d = trace[i][4];
      #5 {g, c, d} = 0;
    end
  end
endmodule
