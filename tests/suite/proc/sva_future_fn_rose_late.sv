/*
:name: sva_future_fn_rose_late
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
:expected_stdout: @sva_future_fn_rose_late.expected
*/
module top;
  bit g, c, d, b, r;
  logic a;
  logic [1:0] v;
  int t;
  global clocking @(posedge g); endclocking
  assert property (@(posedge c) b |-> $rose(b) || $falling_gclk(b)) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic logic [7:0] trace [56] = '{
      8'b0000101z, 8'b01001z00, 8'b01001001, 8'b0001011x, 8'b000001z0, 8'b00001101, 8'b00101100,
      8'b0000101z, 8'b00001x10, 8'b01111000, 8'b001011zx, 8'b01001001, 8'b00111zzx, 8'b01011001,
      8'b001111z0, 8'b01111010, 8'b01101011, 8'b01101110, 8'b01010100, 8'b0010110x, 8'b001111x0,
      8'b00111111, 8'b01011000, 8'b011100z0, 8'b01011xxz, 8'b0111110x, 8'b00100xz0, 8'b01011100,
      8'b01110001, 8'b00111001, 8'b01101x00, 8'b0100101z, 8'b00111111, 8'b01101000, 8'b01101x11,
      8'b0110100x, 8'b00001001, 8'b00100101, 8'b01101010, 8'b00110010, 8'b00111011, 8'b01011101,
      8'b01100111, 8'b00011111, 8'b01001x11, 8'b0001100z, 8'b01010000, 8'b01001001, 8'b0101011x,
      8'b010111z1, 8'b010101z1, 8'b01100100, 8'b00001000, 8'b00011001, 8'b00101000, 8'b00110101};
    {b, a, v} = trace[0][3:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][7];
      if (i + 1 < $size(trace)) {b, a, v} <= trace[i + 1][3:0];
      g = trace[i][6]; c <= trace[i][5]; #0 d = trace[i][4];
      #5 {g, c, d} = 0;
    end
  end
endmodule
