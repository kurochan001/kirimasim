/*
:name: sva_future_clocks_antecedent_early
:description: functions of the next global tick on two clocks, against the Annex F oracle
:tags: proc assert
:type: simulation
:lrm: 1800-2023 14.14 16.9.4 F.5
:oracle: spec
:spec_check: ai
:fourstate: yes
:nondeterministic: no
:generator: gen_sva_future_matrix.py@1
:top_module: top
:expected_stdout: @sva_future_clocks_antecedent_early.expected
*/
module top;
  bit g, c, d, b, r;
  logic a;
  logic [1:0] v;
  int t;
  global clocking @(posedge g); endclocking
  assert property (@(posedge c) $changing_gclk(v) ##1 @(posedge d) b |=> $future_gclk(b)) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic logic [7:0] trace [56] = '{
      8'b01101011, 8'b00101000, 8'b000111zz, 8'b00001010, 8'b01100111, 8'b001010z0, 8'b0101011z,
      8'b000111z1, 8'b01001x1z, 8'b00100110, 8'b00010010, 8'b0110010z, 8'b010010xx, 8'b01101010,
      8'b0010111z, 8'b00000100, 8'b0010110z, 8'b00110101, 8'b0110010x, 8'b0111000z, 8'b00101z00,
      8'b001110xx, 8'b00111z11, 8'b000010z0, 8'b01011101, 8'b010001zz, 8'b00111z10, 8'b00100001,
      8'b010100zz, 8'b00001x00, 8'b01101110, 8'b01101000, 8'b00011z01, 8'b00011111, 8'b01001001,
      8'b00101100, 8'b01001x10, 8'b01111z01, 8'b01011110, 8'b00011001, 8'b01111000, 8'b01101010,
      8'b00001010, 8'b01011010, 8'b00110001, 8'b01001010, 8'b011010x0, 8'b011010xz, 8'b01111110,
      8'b00100110, 8'b0110100z, 8'b01111000, 8'b01011110, 8'b000111z0, 8'b00100000, 8'b00110001};
    {b, a, v} = trace[0][3:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][7];
      if (i + 1 < $size(trace)) {b, a, v} <= trace[i + 1][3:0];
      c = trace[i][5]; g <= trace[i][6]; #0 d = trace[i][4];
      #5 {g, c, d} = 0;
    end
  end
endmodule
