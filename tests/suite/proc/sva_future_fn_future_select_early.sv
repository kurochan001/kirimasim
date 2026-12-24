/*
:name: sva_future_fn_future_select_early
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
:expected_stdout: @sva_future_fn_future_select_early.expected
*/
module top;
  bit g, c, d, b, r;
  logic a;
  logic [1:0] v;
  int t;
  global clocking @(posedge g); endclocking
  assert property (@(posedge c) b |-> $future_gclk(v[1]) == v[0]) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic logic [7:0] trace [56] = '{
      8'b00101x10, 8'b00110100, 8'b00111001, 8'b01001001, 8'b01010z0z, 8'b01101111, 8'b001110x1,
      8'b00111111, 8'b00001101, 8'b000011z0, 8'b00101000, 8'b010111z1, 8'b01111z10, 8'b01111100,
      8'b00010101, 8'b0111100z, 8'b0101100z, 8'b01011001, 8'b01011100, 8'b00001x11, 8'b01001011,
      8'b01011110, 8'b01100000, 8'b01111110, 8'b01011011, 8'b01111001, 8'b01001000, 8'b000111z1,
      8'b001010zz, 8'b01011011, 8'b01110xx1, 8'b01101zzz, 8'b0111100z, 8'b0110111x, 8'b01110100,
      8'b00100011, 8'b00111101, 8'b0110101x, 8'b00101100, 8'b00011011, 8'b0001111x, 8'b01101100,
      8'b00101010, 8'b001111z0, 8'b00010100, 8'b01101z11, 8'b0010011x, 8'b01001010, 8'b00111101,
      8'b01111101, 8'b01001z01, 8'b01110010, 8'b00000011, 8'b00011zx0, 8'b0010101x, 8'b00111111};
    {b, a, v} = trace[0][3:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][7];
      if (i + 1 < $size(trace)) {b, a, v} <= trace[i + 1][3:0];
      c = trace[i][5]; g <= trace[i][6]; #0 d = trace[i][4];
      #5 {g, c, d} = 0;
    end
  end
endmodule
