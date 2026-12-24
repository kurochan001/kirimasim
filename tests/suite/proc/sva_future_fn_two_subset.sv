/*
:name: sva_future_fn_two_subset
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
:expected_stdout: @sva_future_fn_two_subset.expected
*/
module top;
  bit g, c, d, b, r;
  logic a;
  logic [1:0] v;
  int t;
  global clocking @(posedge g); endclocking
  assert property (@(posedge c) b |-> $future_gclk(a) !== a || $steady_gclk(v)) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic logic [7:0] trace [56] = '{
      8'b01101001, 8'b011110zx, 8'b01100x10, 8'b00001z11, 8'b00010000, 8'b00010001, 8'b0101011x,
      8'b01001x0z, 8'b01011x0x, 8'b00011100, 8'b01001z10, 8'b01011101, 8'b00010101, 8'b01110101,
      8'b01111111, 8'b0111111x, 8'b01100010, 8'b011110z0, 8'b0110110x, 8'b01001011, 8'b00001010,
      8'b01011101, 8'b011100z0, 8'b01110011, 8'b0001001z, 8'b01101110, 8'b01110011, 8'b01100x01,
      8'b01100xxx, 8'b01011z11, 8'b011010xz, 8'b00000x10, 8'b011000x0, 8'b00001000, 8'b0111101x,
      8'b00001111, 8'b011110z1, 8'b0001111x, 8'b0001010z, 8'b01011111, 8'b01011111, 8'b01101100,
      8'b01000000, 8'b01101010, 8'b0101000x, 8'b011011zx, 8'b00001110, 8'b01001111, 8'b01100011,
      8'b01100111, 8'b01111000, 8'b01100z11, 8'b01101101, 8'b00000100, 8'b000011zx, 8'b000001zz};
    {b, a, v} = trace[0][3:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][7];
      if (i + 1 < $size(trace)) {b, a, v} <= trace[i + 1][3:0];
      g = trace[i][6]; c = trace[i][5]; #0 d = trace[i][4];
      #5 {g, c, d} = 0;
    end
  end
endmodule
