/*
:name: sva_future_fn_changing_early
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
:expected_stdout: @sva_future_fn_changing_early.expected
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
      8'b00111110, 8'b00011010, 8'b00100101, 8'b01100x11, 8'b0100101z, 8'b00100011, 8'b01111z00,
      8'b010101x1, 8'b0111100z, 8'b00101100, 8'b01111110, 8'b01010011, 8'b00111101, 8'b0111000x,
      8'b00100111, 8'b01011111, 8'b001110z0, 8'b01000011, 8'b00001100, 8'b00111010, 8'b00001100,
      8'b000010x0, 8'b00101z1x, 8'b01000001, 8'b000010z1, 8'b00101110, 8'b0010110z, 8'b00100111,
      8'b00111101, 8'b00101001, 8'b001011x0, 8'b01000zx1, 8'b01001x00, 8'b01101z11, 8'b0110110z,
      8'b0111010z, 8'b000011xx, 8'b00101x00, 8'b00110011, 8'b00001z10, 8'b01111101, 8'b01100101,
      8'b011010z1, 8'b011000x1, 8'b01111111, 8'b00011100, 8'b0111101z, 8'b000101zx, 8'b00000100,
      8'b00100111, 8'b0001100x, 8'b01001x11, 8'b011011x0, 8'b00000001, 8'b00110100, 8'b00111x00};
    {b, a, v} = trace[0][3:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][7];
      if (i + 1 < $size(trace)) {b, a, v} <= trace[i + 1][3:0];
      c = trace[i][5]; g <= trace[i][6]; #0 d = trace[i][4];
      #5 {g, c, d} = 0;
    end
  end
endmodule
