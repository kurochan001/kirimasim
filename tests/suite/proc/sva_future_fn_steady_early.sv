/*
:name: sva_future_fn_steady_early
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
:expected_stdout: @sva_future_fn_steady_early.expected
*/
module top;
  bit g, c, d, b, r;
  logic a;
  logic [1:0] v;
  int t;
  global clocking @(posedge g); endclocking
  assert property (@(posedge c) b |-> $steady_gclk(a)) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic logic [7:0] trace [56] = '{
      8'b00001100, 8'b01001101, 8'b01000100, 8'b00000010, 8'b00000x01, 8'b01101001, 8'b01111001,
      8'b01000x01, 8'b01011z01, 8'b00101111, 8'b01110100, 8'b01001z11, 8'b001110x1, 8'b00101111,
      8'b00001100, 8'b001011x1, 8'b01011011, 8'b00110111, 8'b01011100, 8'b01110001, 8'b01111110,
      8'b0001000x, 8'b010011z1, 8'b0101011z, 8'b00110z00, 8'b00001001, 8'b01000001, 8'b000001x1,
      8'b00111100, 8'b00011z1z, 8'b01111x01, 8'b001111x0, 8'b00000110, 8'b001011z0, 8'b00100z10,
      8'b0101111x, 8'b01011010, 8'b00011110, 8'b001011z1, 8'b001010z0, 8'b000001xz, 8'b01101000,
      8'b00010xz1, 8'b01011011, 8'b01110011, 8'b00111101, 8'b00110x01, 8'b0000110z, 8'b0011101x,
      8'b01101111, 8'b00011110, 8'b00001111, 8'b00001111, 8'b00000011, 8'b00101110, 8'b0010111x};
    {b, a, v} = trace[0][3:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][7];
      if (i + 1 < $size(trace)) {b, a, v} <= trace[i + 1][3:0];
      c = trace[i][5]; g <= trace[i][6]; #0 d = trace[i][4];
      #5 {g, c, d} = 0;
    end
  end
endmodule
