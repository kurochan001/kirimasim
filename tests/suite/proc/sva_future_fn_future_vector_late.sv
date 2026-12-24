/*
:name: sva_future_fn_future_vector_late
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
:expected_stdout: @sva_future_fn_future_vector_late.expected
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
      8'b00010111, 8'b01111001, 8'b01001100, 8'b00111110, 8'b00000001, 8'b00001110, 8'b00101x1z,
      8'b010010z0, 8'b011000x1, 8'b01010101, 8'b01101111, 8'b01101x00, 8'b00111100, 8'b01001100,
      8'b00111010, 8'b011110x0, 8'b011010z0, 8'b00110110, 8'b00111100, 8'b01011101, 8'b00101z1z,
      8'b00101010, 8'b01111xz0, 8'b01101010, 8'b01011100, 8'b01100001, 8'b0001001z, 8'b0110000x,
      8'b01011111, 8'b00110111, 8'b01110100, 8'b001010x1, 8'b00100101, 8'b00111000, 8'b01101001,
      8'b00111001, 8'b00100z00, 8'b01101110, 8'b01011001, 8'b00111x00, 8'b0001001x, 8'b001011x1,
      8'b00101z01, 8'b00101xz0, 8'b01111011, 8'b01000010, 8'b01001101, 8'b01111011, 8'b01111110,
      8'b00001000, 8'b00000000, 8'b00001010, 8'b00000100, 8'b00000101, 8'b0010010x, 8'b00111010};
    {b, a, v} = trace[0][3:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][7];
      if (i + 1 < $size(trace)) {b, a, v} <= trace[i + 1][3:0];
      g = trace[i][6]; c <= trace[i][5]; #0 d = trace[i][4];
      #5 {g, c, d} = 0;
    end
  end
endmodule
