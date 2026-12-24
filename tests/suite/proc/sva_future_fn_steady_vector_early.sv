/*
:name: sva_future_fn_steady_vector_early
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
:expected_stdout: @sva_future_fn_steady_vector_early.expected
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
      8'b0111011x, 8'b01001010, 8'b01101000, 8'b00001111, 8'b01000001, 8'b00111111, 8'b00110101,
      8'b01111101, 8'b01111111, 8'b011011x0, 8'b00100010, 8'b01110x01, 8'b01101001, 8'b01101001,
      8'b01011xzz, 8'b0010111z, 8'b00101001, 8'b0000110x, 8'b011110xz, 8'b00100001, 8'b000011x0,
      8'b001011x1, 8'b01010110, 8'b01101110, 8'b001110x1, 8'b01001011, 8'b01111101, 8'b011010z1,
      8'b01111001, 8'b000111x1, 8'b01111010, 8'b01101111, 8'b01011110, 8'b01101010, 8'b00001000,
      8'b0100001z, 8'b01110z11, 8'b00010010, 8'b00010111, 8'b00101111, 8'b010010z1, 8'b00111001,
      8'b00111011, 8'b00111x11, 8'b01101011, 8'b01001x0z, 8'b01101100, 8'b01001x1z, 8'b0111110z,
      8'b0010101x, 8'b00110000, 8'b01110111, 8'b010001z1, 8'b0000111x, 8'b00100110, 8'b00111000};
    {b, a, v} = trace[0][3:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][7];
      if (i + 1 < $size(trace)) {b, a, v} <= trace[i + 1][3:0];
      c = trace[i][5]; g <= trace[i][6]; #0 d = trace[i][4];
      #5 {g, c, d} = 0;
    end
  end
endmodule
