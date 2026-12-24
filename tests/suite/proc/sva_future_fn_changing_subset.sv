/*
:name: sva_future_fn_changing_subset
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
:expected_stdout: @sva_future_fn_changing_subset.expected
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
      8'b011100z1, 8'b00011x10, 8'b01111x1x, 8'b0110111z, 8'b01000011, 8'b00001x00, 8'b01101110,
      8'b01101z10, 8'b00011111, 8'b010011x0, 8'b00001z01, 8'b01111110, 8'b00011000, 8'b00011111,
      8'b00011000, 8'b01110010, 8'b01010001, 8'b01110111, 8'b01111110, 8'b00010011, 8'b01011100,
      8'b01101101, 8'b01111111, 8'b01111111, 8'b01111110, 8'b01010111, 8'b00010000, 8'b01101zz1,
      8'b01100001, 8'b01001000, 8'b01110100, 8'b00011101, 8'b01011000, 8'b01010110, 8'b01101x11,
      8'b01111010, 8'b01100110, 8'b01110000, 8'b000111x1, 8'b00011001, 8'b01110000, 8'b011010z1,
      8'b00011000, 8'b01101z10, 8'b01000010, 8'b01111011, 8'b00001111, 8'b00011100, 8'b01110011,
      8'b011110xx, 8'b01011111, 8'b011000xx, 8'b01110011, 8'b0001001z, 8'b000100z0, 8'b00010z00};
    {b, a, v} = trace[0][3:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][7];
      if (i + 1 < $size(trace)) {b, a, v} <= trace[i + 1][3:0];
      g = trace[i][6]; c = trace[i][5]; #0 d = trace[i][4];
      #5 {g, c, d} = 0;
    end
  end
endmodule
