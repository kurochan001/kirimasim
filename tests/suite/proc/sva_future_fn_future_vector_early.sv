/*
:name: sva_future_fn_future_vector_early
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
:expected_stdout: @sva_future_fn_future_vector_early.expected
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
      8'b00001000, 8'b01010000, 8'b01001110, 8'b01101110, 8'b01111101, 8'b0101111z, 8'b00100001,
      8'b01110001, 8'b01101011, 8'b00001010, 8'b00110010, 8'b00111100, 8'b00001011, 8'b01101xz1,
      8'b01100110, 8'b00111110, 8'b01001111, 8'b01000111, 8'b00010011, 8'b00011011, 8'b00110101,
      8'b01100110, 8'b00010z11, 8'b00101001, 8'b0100100x, 8'b01100101, 8'b01010001, 8'b00001101,
      8'b01101x11, 8'b01001010, 8'b0100000z, 8'b01000110, 8'b00011100, 8'b00000101, 8'b00101x10,
      8'b01111110, 8'b01101zx1, 8'b00110011, 8'b01100000, 8'b01111001, 8'b01101z00, 8'b00000101,
      8'b01001010, 8'b000001z1, 8'b00011x11, 8'b00100011, 8'b011010zz, 8'b00101011, 8'b00111z00,
      8'b01111110, 8'b01111111, 8'b01101111, 8'b01011000, 8'b00001100, 8'b0011101x, 8'b00110100};
    {b, a, v} = trace[0][3:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][7];
      if (i + 1 < $size(trace)) {b, a, v} <= trace[i + 1][3:0];
      c = trace[i][5]; g <= trace[i][6]; #0 d = trace[i][4];
      #5 {g, c, d} = 0;
    end
  end
endmodule
