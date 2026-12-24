/*
:name: sva_future_fn_rising_vector_subset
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
:expected_stdout: @sva_future_fn_rising_vector_subset.expected
*/
module top;
  bit g, c, d, b, r;
  logic a;
  logic [1:0] v;
  int t;
  global clocking @(posedge g); endclocking
  assert property (@(posedge c) b |-> $rising_gclk(v)) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic logic [7:0] trace [56] = '{
      8'b01111101, 8'b00001001, 8'b01111000, 8'b01011z10, 8'b010011z0, 8'b01111110, 8'b00011011,
      8'b00011010, 8'b01011111, 8'b01101101, 8'b0111101z, 8'b01101000, 8'b01011011, 8'b00000101,
      8'b00000x10, 8'b01011100, 8'b01101011, 8'b01110000, 8'b01111010, 8'b01111z00, 8'b01101z00,
      8'b011011z1, 8'b00001011, 8'b01101111, 8'b010101x0, 8'b011010z1, 8'b01100x11, 8'b00001111,
      8'b01110010, 8'b01101011, 8'b01011110, 8'b00010z00, 8'b01111010, 8'b01101x11, 8'b000111z1,
      8'b011110x1, 8'b00001110, 8'b01100000, 8'b01111z11, 8'b01000110, 8'b01111010, 8'b01100000,
      8'b000111z1, 8'b011110x0, 8'b00010010, 8'b011111zz, 8'b01110z0x, 8'b01111110, 8'b01001x01,
      8'b01100011, 8'b0111011x, 8'b01000110, 8'b00001111, 8'b000011z0, 8'b0000000z, 8'b00011110};
    {b, a, v} = trace[0][3:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][7];
      if (i + 1 < $size(trace)) {b, a, v} <= trace[i + 1][3:0];
      g = trace[i][6]; c = trace[i][5]; #0 d = trace[i][4];
      #5 {g, c, d} = 0;
    end
  end
endmodule
