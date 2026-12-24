/*
:name: sva_future_until_late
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
:expected_stdout: @sva_future_until_late.expected
*/
module top;
  bit g, c, d, b, r;
  logic a;
  logic [1:0] v;
  int t;
  global clocking @(posedge g); endclocking
  assert property (@(posedge c) b s_until $changing_gclk(v)) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic logic [7:0] trace [56] = '{
      8'b01111011, 8'b01011111, 8'b00111010, 8'b00010001, 8'b001110z1, 8'b01001100, 8'b0010111x,
      8'b001101x0, 8'b00000110, 8'b011000x1, 8'b01111001, 8'b00111001, 8'b00011000, 8'b00110011,
      8'b011001x0, 8'b01110111, 8'b001000x1, 8'b00001100, 8'b00010010, 8'b00001100, 8'b0101101z,
      8'b01000111, 8'b01101011, 8'b000010z0, 8'b01011011, 8'b01011001, 8'b01110x01, 8'b00011x10,
      8'b00100111, 8'b00101111, 8'b00111011, 8'b01011011, 8'b01011011, 8'b01101010, 8'b0111101x,
      8'b000101z1, 8'b01101101, 8'b0110100x, 8'b00111100, 8'b00111111, 8'b00101110, 8'b00001xx0,
      8'b00110000, 8'b010010x0, 8'b00001z01, 8'b010011xx, 8'b011110xx, 8'b00110100, 8'b01101100,
      8'b0100110z, 8'b01111101, 8'b00110001, 8'b01011101, 8'b00011001, 8'b001111x0, 8'b0011100z};
    {b, a, v} = trace[0][3:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][7];
      if (i + 1 < $size(trace)) {b, a, v} <= trace[i + 1][3:0];
      g = trace[i][6]; c <= trace[i][5]; #0 d = trace[i][4];
      #5 {g, c, d} = 0;
    end
  end
endmodule
