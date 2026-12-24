/*
:name: sva_future_fn_future_early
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
:expected_stdout: @sva_future_fn_future_early.expected
*/
module top;
  bit g, c, d, b, r;
  logic a;
  logic [1:0] v;
  int t;
  global clocking @(posedge g); endclocking
  assert property (@(posedge c) b |-> $future_gclk(a)) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic logic [7:0] trace [56] = '{
      8'b00011110, 8'b01100010, 8'b00100100, 8'b01101111, 8'b00001x01, 8'b00111011, 8'b01111100,
      8'b01110101, 8'b00011000, 8'b01111x01, 8'b01011110, 8'b01000111, 8'b01010z00, 8'b01101111,
      8'b0100110x, 8'b010011z1, 8'b00100001, 8'b01111z01, 8'b01101111, 8'b00000011, 8'b00011010,
      8'b00011110, 8'b00101110, 8'b011111x1, 8'b01101x10, 8'b0110110x, 8'b010111x0, 8'b01101011,
      8'b01101x10, 8'b011010z1, 8'b0110101z, 8'b01100100, 8'b01001011, 8'b01001101, 8'b0000100z,
      8'b01011x0z, 8'b01001000, 8'b00110011, 8'b00111110, 8'b01101z11, 8'b00110011, 8'b00011001,
      8'b01101011, 8'b01011100, 8'b001000z0, 8'b00101110, 8'b00110000, 8'b00101011, 8'b00011010,
      8'b001010x0, 8'b01001101, 8'b0110111x, 8'b00010z00, 8'b00011110, 8'b00111010, 8'b001101z0};
    {b, a, v} = trace[0][3:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][7];
      if (i + 1 < $size(trace)) {b, a, v} <= trace[i + 1][3:0];
      c = trace[i][5]; g <= trace[i][6]; #0 d = trace[i][4];
      #5 {g, c, d} = 0;
    end
  end
endmodule
