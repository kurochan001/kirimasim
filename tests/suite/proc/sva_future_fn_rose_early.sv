/*
:name: sva_future_fn_rose_early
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
:expected_stdout: @sva_future_fn_rose_early.expected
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
      8'b000110x1, 8'b01101x1z, 8'b0101001x, 8'b001001x1, 8'b01111111, 8'b001010zx, 8'b01111111,
      8'b0110100z, 8'b00101101, 8'b00101101, 8'b00111101, 8'b00101101, 8'b01110100, 8'b01010000,
      8'b00111x10, 8'b010011z0, 8'b01001101, 8'b001010xz, 8'b01001001, 8'b010011z1, 8'b00110xz1,
      8'b0101000z, 8'b00111001, 8'b01101001, 8'b00000100, 8'b00111010, 8'b00101101, 8'b00011000,
      8'b00111010, 8'b0000111x, 8'b01000x10, 8'b00111101, 8'b01110011, 8'b01001011, 8'b01001000,
      8'b0001111z, 8'b00101011, 8'b00101100, 8'b01111x01, 8'b00110z10, 8'b01111011, 8'b00001101,
      8'b00011101, 8'b01011110, 8'b00111011, 8'b01011110, 8'b00011x00, 8'b01110011, 8'b011101z1,
      8'b01001001, 8'b01001001, 8'b00000001, 8'b00011z01, 8'b00000111, 8'b00111110, 8'b00101101};
    {b, a, v} = trace[0][3:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][7];
      if (i + 1 < $size(trace)) {b, a, v} <= trace[i + 1][3:0];
      c = trace[i][5]; g <= trace[i][6]; #0 d = trace[i][4];
      #5 {g, c, d} = 0;
    end
  end
endmodule
