/*
:name: sva_future_fn_past_early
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
:expected_stdout: @sva_future_fn_past_early.expected
*/
module top;
  bit g, c, d, b, r;
  logic a;
  logic [1:0] v;
  int t;
  global clocking @(posedge g); endclocking
  assert property (@(posedge c) b |-> $past(a) === $future_gclk(a)) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic logic [7:0] trace [56] = '{
      8'b01111000, 8'b01101x0x, 8'b01001z1z, 8'b01101101, 8'b01111z0z, 8'b010111xz, 8'b0111100x,
      8'b01101111, 8'b00110zx0, 8'b00000011, 8'b01101x10, 8'b0000111z, 8'b00010100, 8'b00111100,
      8'b01011110, 8'b00111111, 8'b0010110x, 8'b00000111, 8'b01010010, 8'b01111000, 8'b00100000,
      8'b010111z1, 8'b00011100, 8'b0001100x, 8'b01000z10, 8'b01101110, 8'b01011010, 8'b01010000,
      8'b0010000z, 8'b01000zz0, 8'b00101101, 8'b011011z1, 8'b01111101, 8'b0011111z, 8'b01111011,
      8'b0100101z, 8'b00101100, 8'b0001100x, 8'b01111111, 8'b01101101, 8'b010000z0, 8'b001101z0,
      8'b01011100, 8'b00010110, 8'b01110111, 8'b00000z00, 8'b01010x1z, 8'b01101101, 8'b00001001,
      8'b001011z1, 8'b01110z01, 8'b00001110, 8'b0000101x, 8'b00001011, 8'b00111100, 8'b00101zz1};
    {b, a, v} = trace[0][3:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][7];
      if (i + 1 < $size(trace)) {b, a, v} <= trace[i + 1][3:0];
      c = trace[i][5]; g <= trace[i][6]; #0 d = trace[i][4];
      #5 {g, c, d} = 0;
    end
  end
endmodule
