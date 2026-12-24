/*
:name: sva_future_fn_rising_vector_late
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
:expected_stdout: @sva_future_fn_rising_vector_late.expected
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
      8'b01111111, 8'b00111001, 8'b00101111, 8'b01101000, 8'b00000x10, 8'b01111100, 8'b01111000,
      8'b01001011, 8'b00101000, 8'b00110z0z, 8'b011010x0, 8'b01011z00, 8'b00111001, 8'b01110010,
      8'b01001011, 8'b01001110, 8'b0001111x, 8'b00101010, 8'b00111011, 8'b01000000, 8'b0010101z,
      8'b01011000, 8'b00001010, 8'b00101111, 8'b011000z0, 8'b01111101, 8'b011011z1, 8'b01101001,
      8'b00000x01, 8'b00111001, 8'b00010000, 8'b01010111, 8'b00001x01, 8'b01110110, 8'b01010101,
      8'b00101011, 8'b0000000z, 8'b01010101, 8'b00010x10, 8'b00110zz1, 8'b01011011, 8'b00000000,
      8'b01111100, 8'b01101z10, 8'b01010110, 8'b0011111x, 8'b01110010, 8'b00100000, 8'b00101010,
      8'b0011100x, 8'b01000z00, 8'b00011010, 8'b0100011z, 8'b00000101, 8'b00101100, 8'b00111110};
    {b, a, v} = trace[0][3:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][7];
      if (i + 1 < $size(trace)) {b, a, v} <= trace[i + 1][3:0];
      g = trace[i][6]; c <= trace[i][5]; #0 d = trace[i][4];
      #5 {g, c, d} = 0;
    end
  end
endmodule
