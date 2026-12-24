/*
:name: sva_future_disable_consequent_next_late
:description: a disable condition between the ticks, against the Annex F oracle
:tags: proc assert
:type: simulation
:lrm: 1800-2023 14.14 16.9.4 F.5
:oracle: spec
:spec_check: ai
:fourstate: yes
:nondeterministic: no
:generator: gen_sva_future_matrix.py@1
:top_module: top
:expected_stdout: @sva_future_disable_consequent_next_late.expected
*/
module top;
  bit g, c, d, b, r;
  logic a;
  logic [1:0] v;
  int t;
  global clocking @(posedge g); endclocking
  assert property (@(posedge c) disable iff (r) b |=> $changing_gclk(v)) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic logic [7:0] trace [56] = '{
      8'b00111101, 8'b00101110, 8'b001011z1, 8'b01101z00, 8'b0110010x, 8'b000110x0, 8'b01100111,
      8'b100011z1, 8'b00000110, 8'b000010x0, 8'b011110zz, 8'b00000001, 8'b0100110x, 8'b01101000,
      8'b11111110, 8'b00111010, 8'b01001000, 8'b00001011, 8'b01100101, 8'b00110011, 8'b01000100,
      8'b00010x01, 8'b001010xz, 8'b00111001, 8'b00110111, 8'b11101x01, 8'b11111z00, 8'b01101110,
      8'b0101100z, 8'b01111100, 8'b00011101, 8'b11111110, 8'b0001100x, 8'b00011011, 8'b01111000,
      8'b0110000x, 8'b00111110, 8'b01101111, 8'b000011z1, 8'b1011110z, 8'b00000101, 8'b0001000z,
      8'b00011x11, 8'b01100z01, 8'b00101111, 8'b00101010, 8'b00000100, 8'b111111z1, 8'b00100010,
      8'b00101001, 8'b001101x1, 8'b00101101, 8'b01001001, 8'b00001100, 8'b00100x11, 8'b00101111};
    {b, a, v} = trace[0][3:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][7];
      if (i + 1 < $size(trace)) {b, a, v} <= trace[i + 1][3:0];
      g = trace[i][6]; c <= trace[i][5]; #0 d = trace[i][4];
      #5 {g, c, d} = 0;
    end
  end
endmodule
