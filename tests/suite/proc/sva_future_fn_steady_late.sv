/*
:name: sva_future_fn_steady_late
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
:expected_stdout: @sva_future_fn_steady_late.expected
*/
module top;
  bit g, c, d, b, r;
  logic a;
  logic [1:0] v;
  int t;
  global clocking @(posedge g); endclocking
  assert property (@(posedge c) b |-> $steady_gclk(a)) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic logic [7:0] trace [56] = '{
      8'b0000110x, 8'b00111001, 8'b01101x0x, 8'b00100100, 8'b00101100, 8'b01001z10, 8'b00001100,
      8'b01100010, 8'b00011110, 8'b01111111, 8'b0010000z, 8'b00101x00, 8'b011000x0, 8'b01101110,
      8'b01100000, 8'b01101101, 8'b01010101, 8'b01011100, 8'b00001110, 8'b01011111, 8'b0011110x,
      8'b010100z1, 8'b01101000, 8'b00011z10, 8'b00101110, 8'b0111101x, 8'b00001000, 8'b00101z1z,
      8'b01100011, 8'b00010z11, 8'b01011100, 8'b01110100, 8'b01100010, 8'b00101011, 8'b01111z11,
      8'b0000110z, 8'b00011111, 8'b01111010, 8'b00101101, 8'b01111111, 8'b01111010, 8'b011111z1,
      8'b01110111, 8'b0010010z, 8'b00111111, 8'b01101101, 8'b0011000x, 8'b011111xx, 8'b0101001x,
      8'b00010000, 8'b01111010, 8'b00010100, 8'b00001100, 8'b0001011z, 8'b001100xx, 8'b00111111};
    {b, a, v} = trace[0][3:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][7];
      if (i + 1 < $size(trace)) {b, a, v} <= trace[i + 1][3:0];
      g = trace[i][6]; c <= trace[i][5]; #0 d = trace[i][4];
      #5 {g, c, d} = 0;
    end
  end
endmodule
