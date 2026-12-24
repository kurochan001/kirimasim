/*
:name: sva_future_fn_future_subset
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
:expected_stdout: @sva_future_fn_future_subset.expected
*/
module top;
  bit g, c, d, b, r;
  logic a;
  logic [1:0] v;
  int t;
  global clocking @(posedge g); endclocking
  assert property (@(posedge c) b |-> $future_gclk(a)) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic logic [7:0] trace [56] = '{
      8'b01101100, 8'b011010x1, 8'b01001000, 8'b01011011, 8'b01111000, 8'b000011x0, 8'b01001010,
      8'b011011x0, 8'b0101111z, 8'b00010111, 8'b01111101, 8'b00011010, 8'b01101x11, 8'b01001111,
      8'b00001101, 8'b00011010, 8'b0110100x, 8'b00001z1z, 8'b00011001, 8'b01111001, 8'b01101110,
      8'b010001z0, 8'b0110101x, 8'b01011000, 8'b01100110, 8'b01101x00, 8'b01111110, 8'b011110zz,
      8'b01101z01, 8'b00011101, 8'b01101z01, 8'b01011110, 8'b00001010, 8'b01011010, 8'b01100001,
      8'b00010z1x, 8'b00011101, 8'b01101111, 8'b01100110, 8'b01001x10, 8'b0111001z, 8'b01111xz0,
      8'b00010111, 8'b01111010, 8'b00001100, 8'b011100x0, 8'b00000111, 8'b00001z01, 8'b01101110,
      8'b0110110x, 8'b00011001, 8'b01111z10, 8'b0111110x, 8'b00011011, 8'b0001100z, 8'b00011000};
    {b, a, v} = trace[0][3:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][7];
      if (i + 1 < $size(trace)) {b, a, v} <= trace[i + 1][3:0];
      g = trace[i][6]; c = trace[i][5]; #0 d = trace[i][4];
      #5 {g, c, d} = 0;
    end
  end
endmodule
