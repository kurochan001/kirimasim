/*
:name: sva_future_fn_future_expression_subset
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
:expected_stdout: @sva_future_fn_future_expression_subset.expected
*/
module top;
  bit g, c, d, b, r;
  logic a;
  logic [1:0] v;
  int t;
  global clocking @(posedge g); endclocking
  assert property (@(posedge c) b |-> $future_gclk(a ^ b)) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic logic [7:0] trace [56] = '{
      8'b000111x0, 8'b01101010, 8'b01011001, 8'b01010101, 8'b00011000, 8'b01101100, 8'b01101101,
      8'b01100100, 8'b0101011x, 8'b01100010, 8'b01001z0x, 8'b01111111, 8'b01101011, 8'b01110z11,
      8'b00011xx0, 8'b00011101, 8'b01111z01, 8'b01111x01, 8'b00001101, 8'b00011110, 8'b000111x1,
      8'b010110z1, 8'b00011111, 8'b01001111, 8'b01011x1z, 8'b01101100, 8'b00001110, 8'b01101101,
      8'b0110110z, 8'b00011110, 8'b01111110, 8'b01011x11, 8'b0110110x, 8'b01010100, 8'b0001101x,
      8'b01011000, 8'b01101000, 8'b01010zz1, 8'b01101zx0, 8'b011011z1, 8'b01111001, 8'b00011z11,
      8'b01100001, 8'b01111111, 8'b01101111, 8'b01101010, 8'b00011001, 8'b000000z0, 8'b01010x01,
      8'b0110101z, 8'b000011x1, 8'b01111011, 8'b01111111, 8'b00011111, 8'b000111z0, 8'b00001011};
    {b, a, v} = trace[0][3:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][7];
      if (i + 1 < $size(trace)) {b, a, v} <= trace[i + 1][3:0];
      g = trace[i][6]; c = trace[i][5]; #0 d = trace[i][4];
      #5 {g, c, d} = 0;
    end
  end
endmodule
