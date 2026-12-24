/*
:name: sva_future_fn_steady_vector_subset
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
:expected_stdout: @sva_future_fn_steady_vector_subset.expected
*/
module top;
  bit g, c, d, b, r;
  logic a;
  logic [1:0] v;
  int t;
  global clocking @(posedge g); endclocking
  assert property (@(posedge c) b |-> $steady_gclk(v)) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic logic [7:0] trace [56] = '{
      8'b01111110, 8'b00010000, 8'b01101001, 8'b01010100, 8'b00011010, 8'b00010110, 8'b010111x0,
      8'b000110z0, 8'b01111001, 8'b01100011, 8'b01110zx0, 8'b01001z11, 8'b01110x01, 8'b011111xx,
      8'b01001z10, 8'b0100110z, 8'b01001010, 8'b01101zz0, 8'b01101110, 8'b00010110, 8'b00011011,
      8'b01100111, 8'b01100z00, 8'b00001x01, 8'b010111x0, 8'b00011110, 8'b01111100, 8'b01110101,
      8'b00000110, 8'b01100100, 8'b01001101, 8'b01101100, 8'b01101010, 8'b01100110, 8'b00011111,
      8'b011000z0, 8'b01101010, 8'b011111xx, 8'b01100zx0, 8'b01000010, 8'b01001001, 8'b01101010,
      8'b01111101, 8'b01100100, 8'b01111110, 8'b01011100, 8'b01100001, 8'b00011111, 8'b011100z0,
      8'b00000zx0, 8'b00000100, 8'b00011z01, 8'b01111x11, 8'b00010x00, 8'b00011x0z, 8'b00000101};
    {b, a, v} = trace[0][3:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][7];
      if (i + 1 < $size(trace)) {b, a, v} <= trace[i + 1][3:0];
      g = trace[i][6]; c = trace[i][5]; #0 d = trace[i][4];
      #5 {g, c, d} = 0;
    end
  end
endmodule
