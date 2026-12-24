/*
:name: sva_future_fn_rising_subset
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
:expected_stdout: @sva_future_fn_rising_subset.expected
*/
module top;
  bit g, c, d, b, r;
  logic a;
  logic [1:0] v;
  int t;
  global clocking @(posedge g); endclocking
  assert property (@(posedge c) b |-> $rising_gclk(a)) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic logic [7:0] trace [56] = '{
      8'b01010z10, 8'b01010100, 8'b00001000, 8'b0111001z, 8'b010111x1, 8'b01011000, 8'b01111001,
      8'b01101011, 8'b01111111, 8'b011011x0, 8'b01101110, 8'b000101x1, 8'b0100111z, 8'b01101001,
      8'b0111110x, 8'b01100x10, 8'b01111000, 8'b0111111z, 8'b00001010, 8'b00000011, 8'b01101101,
      8'b01111101, 8'b01101x11, 8'b000101xx, 8'b000111xz, 8'b000101z0, 8'b00011z11, 8'b0000101x,
      8'b01111001, 8'b01001000, 8'b000100x0, 8'b01011101, 8'b00011111, 8'b01010100, 8'b011110z1,
      8'b011110x1, 8'b01100101, 8'b00001111, 8'b01111000, 8'b01111x11, 8'b00011010, 8'b0110000x,
      8'b010111x0, 8'b011110x0, 8'b010001z0, 8'b01111111, 8'b01111110, 8'b01100001, 8'b01101101,
      8'b01101111, 8'b011111z0, 8'b01100110, 8'b011111z0, 8'b0000001x, 8'b00000010, 8'b00001001};
    {b, a, v} = trace[0][3:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][7];
      if (i + 1 < $size(trace)) {b, a, v} <= trace[i + 1][3:0];
      g = trace[i][6]; c = trace[i][5]; #0 d = trace[i][4];
      #5 {g, c, d} = 0;
    end
  end
endmodule
