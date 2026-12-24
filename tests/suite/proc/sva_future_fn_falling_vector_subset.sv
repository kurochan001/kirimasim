/*
:name: sva_future_fn_falling_vector_subset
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
:expected_stdout: @sva_future_fn_falling_vector_subset.expected
*/
module top;
  bit g, c, d, b, r;
  logic a;
  logic [1:0] v;
  int t;
  global clocking @(posedge g); endclocking
  assert property (@(posedge c) b |-> $falling_gclk(v)) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic logic [7:0] trace [56] = '{
      8'b01100101, 8'b010001z0, 8'b01111011, 8'b00011011, 8'b01001101, 8'b00011001, 8'b00001zz0,
      8'b0111001x, 8'b011011x0, 8'b01011000, 8'b01011x10, 8'b00010011, 8'b00010011, 8'b01100101,
      8'b00010110, 8'b01010100, 8'b01000010, 8'b00001101, 8'b00011010, 8'b01111100, 8'b01011000,
      8'b01100z01, 8'b01100000, 8'b00011100, 8'b01001000, 8'b00001001, 8'b010000zz, 8'b01111x00,
      8'b00011100, 8'b01001100, 8'b01100001, 8'b01011111, 8'b01010x11, 8'b011010zz, 8'b01101x00,
      8'b01101101, 8'b01111z00, 8'b01101100, 8'b00010111, 8'b0001111x, 8'b0110101z, 8'b01101001,
      8'b011011x1, 8'b0111010x, 8'b01101011, 8'b01101z10, 8'b00011100, 8'b01011100, 8'b01111x01,
      8'b01011001, 8'b01101110, 8'b01111z10, 8'b01101x01, 8'b00001z11, 8'b0000001x, 8'b00001x10};
    {b, a, v} = trace[0][3:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][7];
      if (i + 1 < $size(trace)) {b, a, v} <= trace[i + 1][3:0];
      g = trace[i][6]; c = trace[i][5]; #0 d = trace[i][4];
      #5 {g, c, d} = 0;
    end
  end
endmodule
