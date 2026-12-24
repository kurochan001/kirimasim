/*
:name: sva_future_if_late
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
:expected_stdout: @sva_future_if_late.expected
*/
module top;
  bit g, c, d, b, r;
  logic a;
  logic [1:0] v;
  int t;
  global clocking @(posedge g); endclocking
  assert property (@(posedge c) if ($changing_gclk(v)) b else a) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic logic [7:0] trace [56] = '{
      8'b0000101x, 8'b01101001, 8'b01111110, 8'b00110z00, 8'b00101001, 8'b01111100, 8'b0000101x,
      8'b011111x0, 8'b00111010, 8'b00101001, 8'b01010000, 8'b00011z10, 8'b0010101z, 8'b00111110,
      8'b01001101, 8'b00100z00, 8'b001110x1, 8'b0000110z, 8'b01011z01, 8'b000011x1, 8'b01001101,
      8'b01011111, 8'b00110000, 8'b00101000, 8'b00111110, 8'b00010011, 8'b01101x10, 8'b0000011z,
      8'b01011100, 8'b01110010, 8'b001000z1, 8'b00011x00, 8'b00111111, 8'b01100110, 8'b011111x0,
      8'b00011x10, 8'b00110100, 8'b011110xx, 8'b011010x1, 8'b0010111x, 8'b001010z0, 8'b00001x00,
      8'b01101x01, 8'b00110011, 8'b011010x0, 8'b00001010, 8'b00100111, 8'b00111001, 8'b00000010,
      8'b00111100, 8'b011110zx, 8'b00010101, 8'b01101zz1, 8'b0000111z, 8'b001000z1, 8'b00101x00};
    {b, a, v} = trace[0][3:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][7];
      if (i + 1 < $size(trace)) {b, a, v} <= trace[i + 1][3:0];
      g = trace[i][6]; c <= trace[i][5]; #0 d = trace[i][4];
      #5 {g, c, d} = 0;
    end
  end
endmodule
