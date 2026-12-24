/*
:name: sva_future_fn_falling_late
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
:expected_stdout: @sva_future_fn_falling_late.expected
*/
module top;
  bit g, c, d, b, r;
  logic a;
  logic [1:0] v;
  int t;
  global clocking @(posedge g); endclocking
  assert property (@(posedge c) b |-> $falling_gclk(a)) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic logic [7:0] trace [56] = '{
      8'b01010101, 8'b01111101, 8'b01100zzz, 8'b01101001, 8'b011111x0, 8'b010110z1, 8'b01011011,
      8'b01001z00, 8'b01101100, 8'b00010z00, 8'b01011000, 8'b01110010, 8'b00001z11, 8'b0011111x,
      8'b01110011, 8'b00101011, 8'b00101110, 8'b01101011, 8'b01101100, 8'b01010011, 8'b01011100,
      8'b01111000, 8'b01110100, 8'b00001zx1, 8'b01100110, 8'b00111000, 8'b01011001, 8'b00011x0z,
      8'b01110001, 8'b00000000, 8'b00001001, 8'b000011x1, 8'b00011110, 8'b00101101, 8'b01001011,
      8'b00101z11, 8'b00101z11, 8'b00111011, 8'b011111x0, 8'b011101z1, 8'b01101110, 8'b00011101,
      8'b00011x10, 8'b010001z1, 8'b00000010, 8'b011001z0, 8'b00100001, 8'b00101001, 8'b01110011,
      8'b0011111z, 8'b00011100, 8'b011001x0, 8'b000010z0, 8'b0000000z, 8'b00100010, 8'b00111011};
    {b, a, v} = trace[0][3:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][7];
      if (i + 1 < $size(trace)) {b, a, v} <= trace[i + 1][3:0];
      g = trace[i][6]; c <= trace[i][5]; #0 d = trace[i][4];
      #5 {g, c, d} = 0;
    end
  end
endmodule
