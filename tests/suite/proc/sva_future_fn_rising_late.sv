/*
:name: sva_future_fn_rising_late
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
:expected_stdout: @sva_future_fn_rising_late.expected
*/
module top;
  bit g, c, d, b, r;
  logic a;
  logic [1:0] v;
  int t;
  global clocking @(posedge g); endclocking
  assert property (@(posedge c) b |-> $rising_gclk(a)) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic logic [7:0] trace [56] = '{
      8'b01101zx1, 8'b01011100, 8'b01000x11, 8'b0111110z, 8'b0000010z, 8'b01101x00, 8'b011010z0,
      8'b01111x01, 8'b01100001, 8'b011111z0, 8'b01100001, 8'b00001z11, 8'b01001010, 8'b00011100,
      8'b01001z00, 8'b00011111, 8'b01011111, 8'b010111z0, 8'b01110011, 8'b0011011x, 8'b01000100,
      8'b01100110, 8'b01110101, 8'b00001010, 8'b00110x1z, 8'b01001111, 8'b00100z01, 8'b01111x01,
      8'b001110x1, 8'b00000000, 8'b01100000, 8'b00110z10, 8'b00111x10, 8'b00010000, 8'b010110z0,
      8'b00111010, 8'b00101101, 8'b00011111, 8'b01100110, 8'b00101z11, 8'b00110zz1, 8'b00101100,
      8'b01101000, 8'b01110111, 8'b00011110, 8'b0000111x, 8'b00011111, 8'b01111001, 8'b0010011x,
      8'b011011z0, 8'b00001000, 8'b010010x1, 8'b01111001, 8'b00011011, 8'b001111z0, 8'b00111x01};
    {b, a, v} = trace[0][3:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][7];
      if (i + 1 < $size(trace)) {b, a, v} <= trace[i + 1][3:0];
      g = trace[i][6]; c <= trace[i][5]; #0 d = trace[i][4];
      #5 {g, c, d} = 0;
    end
  end
endmodule
