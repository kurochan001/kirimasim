/*
:name: sva_future_first_match_late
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
:expected_stdout: @sva_future_first_match_late.expected
*/
module top;
  bit g, c, d, b, r;
  logic a;
  logic [1:0] v;
  int t;
  global clocking @(posedge g); endclocking
  assert property (@(posedge c) first_match(b ##[1:2] $changing_gclk(v)) |=> a) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic logic [7:0] trace [56] = '{
      8'b001010z1, 8'b00001011, 8'b010001x0, 8'b01001z10, 8'b01001z00, 8'b01100110, 8'b01101011,
      8'b0111100z, 8'b011001zz, 8'b01100100, 8'b0111111x, 8'b00101111, 8'b010100xz, 8'b000000z1,
      8'b00111011, 8'b01000000, 8'b01110111, 8'b00101111, 8'b01101x00, 8'b00011z10, 8'b000010x1,
      8'b0110101z, 8'b011101xx, 8'b00101011, 8'b01100000, 8'b0011001x, 8'b01111x1z, 8'b00011x1z,
      8'b011011x0, 8'b00111000, 8'b000011x1, 8'b00111100, 8'b01111001, 8'b01101100, 8'b00001001,
      8'b01110101, 8'b01101100, 8'b001110z0, 8'b00100101, 8'b00001011, 8'b01110101, 8'b011110z0,
      8'b00111000, 8'b01011x10, 8'b00111111, 8'b00011x00, 8'b01011110, 8'b01111z10, 8'b01011011,
      8'b01101111, 8'b01000010, 8'b00111011, 8'b011000x0, 8'b00001110, 8'b00100z00, 8'b00111111};
    {b, a, v} = trace[0][3:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][7];
      if (i + 1 < $size(trace)) {b, a, v} <= trace[i + 1][3:0];
      g = trace[i][6]; c <= trace[i][5]; #0 d = trace[i][4];
      #5 {g, c, d} = 0;
    end
  end
endmodule
