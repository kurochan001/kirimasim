/*
:name: sva_future_fn_two_early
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
:expected_stdout: @sva_future_fn_two_early.expected
*/
module top;
  bit g, c, d, b, r;
  logic a;
  logic [1:0] v;
  int t;
  global clocking @(posedge g); endclocking
  assert property (@(posedge c) b |-> $future_gclk(a) !== a || $steady_gclk(v)) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic logic [7:0] trace [56] = '{
      8'b00001100, 8'b00100010, 8'b011110xx, 8'b00101z00, 8'b01000101, 8'b01001xz0, 8'b01001110,
      8'b00011001, 8'b01100001, 8'b01011000, 8'b01001011, 8'b00111100, 8'b01111x10, 8'b001101z1,
      8'b011101z0, 8'b011001xx, 8'b01101011, 8'b0111000z, 8'b01010z00, 8'b000011z1, 8'b01101101,
      8'b0110000z, 8'b00001x00, 8'b00101010, 8'b001010x0, 8'b01111z00, 8'b01110110, 8'b00111100,
      8'b01111011, 8'b01110110, 8'b00111000, 8'b011111z0, 8'b00101100, 8'b01011001, 8'b00101110,
      8'b00101x00, 8'b00000100, 8'b01110011, 8'b0111000z, 8'b00011010, 8'b00101z11, 8'b01101010,
      8'b00011100, 8'b00001101, 8'b01101x0z, 8'b01000011, 8'b01111010, 8'b00101010, 8'b00100100,
      8'b00001x11, 8'b01111111, 8'b00000010, 8'b00001100, 8'b00011111, 8'b00101000, 8'b00101010};
    {b, a, v} = trace[0][3:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][7];
      if (i + 1 < $size(trace)) {b, a, v} <= trace[i + 1][3:0];
      c = trace[i][5]; g <= trace[i][6]; #0 d = trace[i][4];
      #5 {g, c, d} = 0;
    end
  end
endmodule
