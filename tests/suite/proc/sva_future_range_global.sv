/*
:name: sva_future_range_global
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
:expected_stdout: @sva_future_range_global.expected
*/
module top;
  bit g, c, d, b, r;
  logic a;
  logic [1:0] v;
  int t;
  global clocking @(posedge g); endclocking
  assert property (@$global_clock b ##[1:2] $changing_gclk(v)) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic logic [7:0] trace [56] = '{
      8'b01100101, 8'b0110110z, 8'b000000xz, 8'b01111z01, 8'b01111110, 8'b01100100, 8'b00011101,
      8'b011000z1, 8'b01100011, 8'b00011z10, 8'b01101111, 8'b01111x10, 8'b01101010, 8'b00001011,
      8'b000100x1, 8'b01111zz1, 8'b01111x00, 8'b01101011, 8'b01111100, 8'b00011000, 8'b01101110,
      8'b00001101, 8'b01101100, 8'b01111101, 8'b00011010, 8'b01101100, 8'b00011000, 8'b01100010,
      8'b00001000, 8'b01101101, 8'b01100101, 8'b01110111, 8'b00011111, 8'b01101010, 8'b01101100,
      8'b00001010, 8'b00001010, 8'b0111101z, 8'b01100100, 8'b01110111, 8'b01100x01, 8'b01101011,
      8'b01111z10, 8'b01110x00, 8'b00010111, 8'b0000011z, 8'b01100101, 8'b01111z00, 8'b00001101,
      8'b01100100, 8'b01111010, 8'b00001010, 8'b011110x1, 8'b01101zz1, 8'b00011110, 8'b01101000};
    {b, a, v} = trace[0][3:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][7];
      if (i + 1 < $size(trace)) {b, a, v} <= trace[i + 1][3:0];
      g = trace[i][6]; c = trace[i][5]; #0 d = trace[i][4];
      #5 {g, c, d} = 0;
    end
  end
endmodule
