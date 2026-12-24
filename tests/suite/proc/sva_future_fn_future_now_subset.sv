/*
:name: sva_future_fn_future_now_subset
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
:expected_stdout: @sva_future_fn_future_now_subset.expected
*/
module top;
  bit g, c, d, b, r;
  logic a;
  logic [1:0] v;
  int t;
  global clocking @(posedge g); endclocking
  assert property (@(posedge c) b |-> $future_gclk(a) && !$sampled(a)) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic logic [7:0] trace [56] = '{
      8'b01111x10, 8'b01110x10, 8'b01001011, 8'b00011001, 8'b00011110, 8'b01111011, 8'b000111x1,
      8'b011111z0, 8'b01000010, 8'b010010z1, 8'b01111000, 8'b000011x1, 8'b01111011, 8'b01100001,
      8'b011001z1, 8'b01111x00, 8'b01101011, 8'b011111x1, 8'b01011x00, 8'b00000z11, 8'b011001x0,
      8'b01111000, 8'b0100110z, 8'b01111110, 8'b01110100, 8'b01110z01, 8'b0111110x, 8'b01111011,
      8'b011111zz, 8'b01101011, 8'b00010001, 8'b00010011, 8'b01101zz1, 8'b01000111, 8'b0100101z,
      8'b011010x1, 8'b00011zx0, 8'b00000001, 8'b00011011, 8'b01101000, 8'b01101010, 8'b01001100,
      8'b0111111z, 8'b01001010, 8'b01100001, 8'b011111x1, 8'b00001x10, 8'b000010z1, 8'b00011100,
      8'b0001111x, 8'b01011010, 8'b010100z0, 8'b00001x00, 8'b0000100x, 8'b000111z0, 8'b00011000};
    {b, a, v} = trace[0][3:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][7];
      if (i + 1 < $size(trace)) {b, a, v} <= trace[i + 1][3:0];
      g = trace[i][6]; c = trace[i][5]; #0 d = trace[i][4];
      #5 {g, c, d} = 0;
    end
  end
endmodule
