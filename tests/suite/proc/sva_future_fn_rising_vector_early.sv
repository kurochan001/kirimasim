/*
:name: sva_future_fn_rising_vector_early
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
:expected_stdout: @sva_future_fn_rising_vector_early.expected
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
      8'b00101010, 8'b01101110, 8'b00010011, 8'b011011x0, 8'b00010111, 8'b01111010, 8'b01011100,
      8'b00001111, 8'b00100010, 8'b00100010, 8'b01010x10, 8'b00101111, 8'b011000x0, 8'b001100x0,
      8'b01100111, 8'b01100x00, 8'b00110x1x, 8'b011111z1, 8'b00111000, 8'b00110110, 8'b000101x0,
      8'b001010x1, 8'b00101000, 8'b01111111, 8'b00111010, 8'b01001011, 8'b01111010, 8'b00010z01,
      8'b010010z1, 8'b0100101x, 8'b00001x1z, 8'b00111x11, 8'b01101101, 8'b01010001, 8'b01001x00,
      8'b01100010, 8'b00111101, 8'b01101100, 8'b011100z1, 8'b01010x11, 8'b0101111z, 8'b00011101,
      8'b01110x0z, 8'b01101001, 8'b00010110, 8'b01001111, 8'b00111100, 8'b01101000, 8'b01000101,
      8'b00110111, 8'b01010111, 8'b000010z1, 8'b00001101, 8'b00011011, 8'b00101000, 8'b00100001};
    {b, a, v} = trace[0][3:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][7];
      if (i + 1 < $size(trace)) {b, a, v} <= trace[i + 1][3:0];
      c = trace[i][5]; g <= trace[i][6]; #0 d = trace[i][4];
      #5 {g, c, d} = 0;
    end
  end
endmodule
