/*
:name: sva_future_fn_future_vector_subset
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
:expected_stdout: @sva_future_fn_future_vector_subset.expected
*/
module top;
  bit g, c, d, b, r;
  logic a;
  logic [1:0] v;
  int t;
  global clocking @(posedge g); endclocking
  assert property (@(posedge c) b |-> $future_gclk(v) === 2'b01) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic logic [7:0] trace [56] = '{
      8'b01111110, 8'b0110010z, 8'b01101001, 8'b0111100x, 8'b00010z00, 8'b00001111, 8'b011000z0,
      8'b01110111, 8'b00010x1x, 8'b01111z10, 8'b00000011, 8'b01111x0x, 8'b01101100, 8'b01000001,
      8'b01101x01, 8'b000011x1, 8'b01111101, 8'b0110101z, 8'b01111100, 8'b01000x1z, 8'b011011z1,
      8'b0000100z, 8'b0111101x, 8'b00001101, 8'b01111001, 8'b01001110, 8'b00001100, 8'b01111001,
      8'b01111111, 8'b01111011, 8'b01101000, 8'b00011000, 8'b00011001, 8'b0110110z, 8'b01111101,
      8'b011110z1, 8'b01001010, 8'b011110x0, 8'b01111001, 8'b01100000, 8'b01111011, 8'b0111100x,
      8'b01100011, 8'b01111110, 8'b010111x1, 8'b01100001, 8'b0110110x, 8'b010001x0, 8'b00000111,
      8'b00001001, 8'b00011010, 8'b01110010, 8'b01111010, 8'b000011z0, 8'b000111z1, 8'b00000000};
    {b, a, v} = trace[0][3:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][7];
      if (i + 1 < $size(trace)) {b, a, v} <= trace[i + 1][3:0];
      g = trace[i][6]; c = trace[i][5]; #0 d = trace[i][4];
      #5 {g, c, d} = 0;
    end
  end
endmodule
