/*
:name: sva_future_antecedent_next_late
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
:expected_stdout: @sva_future_antecedent_next_late.expected
*/
module top;
  bit g, c, d, b, r;
  logic a;
  logic [1:0] v;
  int t;
  global clocking @(posedge g); endclocking
  assert property (@(posedge c) b ##1 $changing_gclk(v) |=> a) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic logic [7:0] trace [56] = '{
      8'b00001000, 8'b0000010x, 8'b01101111, 8'b00101111, 8'b01101010, 8'b01101z0z, 8'b00110010,
      8'b01101z10, 8'b00011z01, 8'b00111010, 8'b01111010, 8'b01100011, 8'b000001x0, 8'b01111010,
      8'b01111x0x, 8'b01111x10, 8'b00000110, 8'b010011x0, 8'b0010011z, 8'b01111101, 8'b01101110,
      8'b011100xz, 8'b01101001, 8'b00111011, 8'b00101010, 8'b01101110, 8'b0010100z, 8'b010111zx,
      8'b01110100, 8'b01001110, 8'b010001xz, 8'b01110011, 8'b01011100, 8'b00010010, 8'b01110101,
      8'b01111111, 8'b01111100, 8'b00111zz0, 8'b00111101, 8'b01011011, 8'b00001110, 8'b00101011,
      8'b01100110, 8'b00001110, 8'b01000x01, 8'b01111101, 8'b00011x10, 8'b00011000, 8'b00001000,
      8'b00111100, 8'b01011z10, 8'b01100001, 8'b00011z01, 8'b0000111x, 8'b00101100, 8'b00101011};
    {b, a, v} = trace[0][3:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][7];
      if (i + 1 < $size(trace)) {b, a, v} <= trace[i + 1][3:0];
      g = trace[i][6]; c <= trace[i][5]; #0 d = trace[i][4];
      #5 {g, c, d} = 0;
    end
  end
endmodule
