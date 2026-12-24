/*
:name: sva_future_antecedent_late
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
:expected_stdout: @sva_future_antecedent_late.expected
*/
module top;
  bit g, c, d, b, r;
  logic a;
  logic [1:0] v;
  int t;
  global clocking @(posedge g); endclocking
  assert property (@(posedge c) $changing_gclk(v) |-> a) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic logic [7:0] trace [56] = '{
      8'b00111010, 8'b000110xx, 8'b0000111z, 8'b00000111, 8'b01110101, 8'b00001101, 8'b00101101,
      8'b01101100, 8'b001001z0, 8'b001100x0, 8'b000010x0, 8'b01110010, 8'b01011100, 8'b01011101,
      8'b010111x0, 8'b00111001, 8'b00011100, 8'b01000x0x, 8'b00111101, 8'b00110001, 8'b0111111x,
      8'b01101x01, 8'b01101110, 8'b00111101, 8'b0101000x, 8'b01111001, 8'b00110z10, 8'b01101010,
      8'b001101x0, 8'b001011z0, 8'b01111100, 8'b00001111, 8'b01110110, 8'b00111x01, 8'b00001011,
      8'b001011z1, 8'b001011x1, 8'b000011z0, 8'b01010110, 8'b00011101, 8'b01011x01, 8'b00110010,
      8'b001000x1, 8'b011010x0, 8'b00011111, 8'b001100z1, 8'b00111101, 8'b01010x1x, 8'b01101010,
      8'b00000x00, 8'b01101100, 8'b01110101, 8'b00011011, 8'b00010010, 8'b00111101, 8'b00101001};
    {b, a, v} = trace[0][3:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][7];
      if (i + 1 < $size(trace)) {b, a, v} <= trace[i + 1][3:0];
      g = trace[i][6]; c <= trace[i][5]; #0 d = trace[i][4];
      #5 {g, c, d} = 0;
    end
  end
endmodule
