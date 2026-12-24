/*
:name: sva_future_clocks_early
:description: a function of the next global tick on another clock, against the Annex F oracle
:tags: proc assert
:type: simulation
:lrm: 1800-2023 14.14 16.9.4 F.5
:oracle: spec
:spec_check: ai
:fourstate: yes
:nondeterministic: no
:generator: gen_sva_future_matrix.py@1
:top_module: top
:expected_stdout: @sva_future_clocks_early.expected
*/
module top;
  bit g, c, d, b, r;
  logic a;
  logic [1:0] v;
  int t;
  global clocking @(posedge g); endclocking
  assert property (@(posedge c) b |=> @(posedge d) $changing_gclk(v)) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic logic [7:0] trace [56] = '{
      8'b010110z0, 8'b00001011, 8'b0100001x, 8'b01001010, 8'b00101111, 8'b0001111z, 8'b00011111,
      8'b00010001, 8'b001011xz, 8'b00010100, 8'b00011010, 8'b001101z0, 8'b011001x1, 8'b0101010x,
      8'b00111001, 8'b01110111, 8'b00001110, 8'b01011xx1, 8'b0101010x, 8'b0111001z, 8'b001111z0,
      8'b000011x1, 8'b00100110, 8'b0001101x, 8'b0000100x, 8'b011111x0, 8'b00001011, 8'b01101x10,
      8'b00111111, 8'b00101010, 8'b01011000, 8'b0110110z, 8'b01110001, 8'b010010x0, 8'b00101110,
      8'b01001001, 8'b01000111, 8'b00011101, 8'b00111001, 8'b001111z0, 8'b01001100, 8'b00011101,
      8'b0110101x, 8'b00101000, 8'b01011111, 8'b01001z10, 8'b0100010z, 8'b00010101, 8'b01111110,
      8'b0100110z, 8'b01101110, 8'b00001000, 8'b00001z11, 8'b00011000, 8'b00111100, 8'b00101z10};
    {b, a, v} = trace[0][3:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][7];
      if (i + 1 < $size(trace)) {b, a, v} <= trace[i + 1][3:0];
      c = trace[i][5]; g <= trace[i][6]; #0 d = trace[i][4];
      #5 {g, c, d} = 0;
    end
  end
endmodule
