/*
:name: sva_future_fn_changing_vector_early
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
:expected_stdout: @sva_future_fn_changing_vector_early.expected
*/
module top;
  bit g, c, d, b, r;
  logic a;
  logic [1:0] v;
  int t;
  global clocking @(posedge g); endclocking
  assert property (@(posedge c) b |-> $changing_gclk({a, v})) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic logic [7:0] trace [56] = '{
      8'b01001011, 8'b0011101x, 8'b00010110, 8'b01101011, 8'b011000xz, 8'b0101001z, 8'b00000001,
      8'b01100001, 8'b01110101, 8'b01111z11, 8'b01111101, 8'b011010x0, 8'b01001x0x, 8'b01111110,
      8'b00110100, 8'b00000x01, 8'b010111xx, 8'b0110110z, 8'b01111110, 8'b0010101z, 8'b0001101z,
      8'b00001111, 8'b01011111, 8'b0100000x, 8'b00101110, 8'b0100011x, 8'b01101111, 8'b011010z0,
      8'b00110001, 8'b01111101, 8'b01010100, 8'b0010111x, 8'b010101zx, 8'b01100000, 8'b01011x00,
      8'b00111z01, 8'b00000xx0, 8'b001001x0, 8'b001011z1, 8'b01001010, 8'b01010000, 8'b00011111,
      8'b01011x10, 8'b0110111z, 8'b00010100, 8'b00101100, 8'b000010x0, 8'b00101100, 8'b000110zz,
      8'b00101111, 8'b00000111, 8'b01110110, 8'b011100x1, 8'b00011010, 8'b00101zx1, 8'b00100001};
    {b, a, v} = trace[0][3:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][7];
      if (i + 1 < $size(trace)) {b, a, v} <= trace[i + 1][3:0];
      c = trace[i][5]; g <= trace[i][6]; #0 d = trace[i][4];
      #5 {g, c, d} = 0;
    end
  end
endmodule
