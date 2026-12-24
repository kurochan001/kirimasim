/*
:name: sva_future_s_always_late
:description: functions of the next global tick in one place of a property, against the Annex F oracle
:tags: proc assert
:type: simulation
:lrm: 1800-2023 14.14 16.9.4 F.5
:oracle: spec
:spec_check: ai
:fourstate: yes
:nondeterministic: no
:generator: gen_sva_future_matrix.py@1
:top_module: top
:expected_stdout: @sva_future_s_always_late.expected
*/
module top;
  bit g, c, d, b, r;
  logic a;
  logic [1:0] v;
  int t;
  global clocking @(posedge g); endclocking
  assert property (@(posedge c) s_always [0:1] ($changing_gclk(v) || $future_gclk(b))) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic logic [7:0] trace [56] = '{
      8'b01011z10, 8'b01011001, 8'b01100011, 8'b011001x0, 8'b00111011, 8'b01101110, 8'b0000000z,
      8'b01101010, 8'b00101101, 8'b010010x0, 8'b01101z1z, 8'b01100001, 8'b01001010, 8'b00011101,
      8'b0001101z, 8'b00111101, 8'b01111101, 8'b01011000, 8'b01001z01, 8'b01111010, 8'b00010101,
      8'b00101101, 8'b00111111, 8'b0110000z, 8'b001011z1, 8'b01110x10, 8'b00101000, 8'b00111101,
      8'b01101101, 8'b001010z0, 8'b0001100z, 8'b00011100, 8'b00101010, 8'b00111110, 8'b01101101,
      8'b01101011, 8'b011110z1, 8'b011111x1, 8'b00111100, 8'b01100011, 8'b01101100, 8'b01110110,
      8'b01111110, 8'b00101101, 8'b01001101, 8'b011010x0, 8'b00001111, 8'b00101011, 8'b01001110,
      8'b00011001, 8'b01111101, 8'b00011z00, 8'b000110x0, 8'b00011010, 8'b00111000, 8'b00111111};
    {b, a, v} = trace[0][3:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][7];
      if (i + 1 < $size(trace)) {b, a, v} <= trace[i + 1][3:0];
      g = trace[i][6]; c <= trace[i][5]; #0 d = trace[i][4];
      #5 {g, c, d} = 0;
    end
  end
endmodule
