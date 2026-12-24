/*
:name: sva_future_fn_future_select_subset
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
:expected_stdout: @sva_future_fn_future_select_subset.expected
*/
module top;
  bit g, c, d, b, r;
  logic a;
  logic [1:0] v;
  int t;
  global clocking @(posedge g); endclocking
  assert property (@(posedge c) b |-> $future_gclk(v[1]) == v[0]) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic logic [7:0] trace [56] = '{
      8'b01001000, 8'b01100111, 8'b0110011x, 8'b01011011, 8'b01011111, 8'b01010110, 8'b01111010,
      8'b01111010, 8'b01101x01, 8'b01001z11, 8'b0111000z, 8'b00001100, 8'b01010011, 8'b01101000,
      8'b01100111, 8'b01111010, 8'b01100110, 8'b010111x0, 8'b01111110, 8'b00010010, 8'b00010111,
      8'b00011001, 8'b01000010, 8'b0001110x, 8'b0111001x, 8'b01101101, 8'b01000011, 8'b01001110,
      8'b01101000, 8'b01111001, 8'b0111100z, 8'b00001z1z, 8'b01001x00, 8'b010111x0, 8'b00011000,
      8'b01011011, 8'b010111zz, 8'b011010xz, 8'b01101101, 8'b01100111, 8'b01011z01, 8'b01011011,
      8'b01101x1z, 8'b0111011z, 8'b01101x01, 8'b011010x0, 8'b01100111, 8'b00011000, 8'b01110100,
      8'b01100001, 8'b011010x0, 8'b010001xx, 8'b011100z0, 8'b00010001, 8'b00001101, 8'b000000xz};
    {b, a, v} = trace[0][3:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][7];
      if (i + 1 < $size(trace)) {b, a, v} <= trace[i + 1][3:0];
      g = trace[i][6]; c = trace[i][5]; #0 d = trace[i][4];
      #5 {g, c, d} = 0;
    end
  end
endmodule
