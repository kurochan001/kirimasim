/*
:name: sva_future_fn_changing_late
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
:expected_stdout: @sva_future_fn_changing_late.expected
*/
module top;
  bit g, c, d, b, r;
  logic a;
  logic [1:0] v;
  int t;
  global clocking @(posedge g); endclocking
  assert property (@(posedge c) b |-> $changing_gclk(a)) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic logic [7:0] trace [56] = '{
      8'b01011z11, 8'b00111011, 8'b011111zz, 8'b01101111, 8'b00101x10, 8'b01110010, 8'b00001000,
      8'b00101x10, 8'b01101z01, 8'b01001110, 8'b0011001x, 8'b01110z11, 8'b00001000, 8'b01001010,
      8'b01001z00, 8'b01110101, 8'b01101000, 8'b0010011x, 8'b0000111x, 8'b01111101, 8'b001010x1,
      8'b01011000, 8'b00000zz1, 8'b00111000, 8'b01000000, 8'b01011x10, 8'b001011x1, 8'b00111z11,
      8'b01001010, 8'b01001101, 8'b01011011, 8'b01001110, 8'b011111xz, 8'b01111z01, 8'b01001100,
      8'b01011010, 8'b00100100, 8'b01110001, 8'b0111100z, 8'b010000x1, 8'b00101101, 8'b01111xx0,
      8'b01110z10, 8'b00010100, 8'b01100000, 8'b0101111z, 8'b01110x01, 8'b00111xz0, 8'b01001000,
      8'b00011110, 8'b010010z1, 8'b00001101, 8'b0001100z, 8'b00011zz1, 8'b00101100, 8'b001010x0};
    {b, a, v} = trace[0][3:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][7];
      if (i + 1 < $size(trace)) {b, a, v} <= trace[i + 1][3:0];
      g = trace[i][6]; c <= trace[i][5]; #0 d = trace[i][4];
      #5 {g, c, d} = 0;
    end
  end
endmodule
