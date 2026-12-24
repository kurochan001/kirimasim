/*
:name: sva_future_fn_future_vector_global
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
:expected_stdout: @sva_future_fn_future_vector_global.expected
*/
module top;
  bit g, c, d, b, r;
  logic a;
  logic [1:0] v;
  int t;
  global clocking @(posedge g); endclocking
  assert property (@$global_clock b |-> $future_gclk(v) === 2'b01) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic logic [7:0] trace [56] = '{
      8'b00001101, 8'b0111100z, 8'b000011z0, 8'b01111z00, 8'b01111x10, 8'b011110x0, 8'b011011xx,
      8'b0111100x, 8'b011100x1, 8'b01110000, 8'b0111010x, 8'b01101x10, 8'b01101011, 8'b01110110,
      8'b000111x1, 8'b01100111, 8'b01101xx0, 8'b01101100, 8'b01110110, 8'b01111110, 8'b01111110,
      8'b01101111, 8'b00001z11, 8'b00011z1z, 8'b00001111, 8'b01101010, 8'b00001010, 8'b01100100,
      8'b01100z10, 8'b000111z1, 8'b011101z0, 8'b000101z0, 8'b00001000, 8'b01101011, 8'b01110101,
      8'b01110100, 8'b01101110, 8'b00000101, 8'b01101011, 8'b000101x0, 8'b011010z1, 8'b01111x10,
      8'b0001011x, 8'b01101100, 8'b00011000, 8'b01101x11, 8'b01111x01, 8'b01101110, 8'b01100111,
      8'b011000xx, 8'b011010z0, 8'b01111000, 8'b000011x1, 8'b011110x0, 8'b01101010, 8'b01101110};
    {b, a, v} = trace[0][3:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][7];
      if (i + 1 < $size(trace)) {b, a, v} <= trace[i + 1][3:0];
      g = trace[i][6]; c = trace[i][5]; #0 d = trace[i][4];
      #5 {g, c, d} = 0;
    end
  end
endmodule
