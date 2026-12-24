/*
:name: sva_future_disable_range_global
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
:expected_stdout: @sva_future_disable_range_global.expected
*/
module top;
  bit g, c, d, b, r;
  logic a;
  logic [1:0] v;
  int t;
  global clocking @(posedge g); endclocking
  assert property (@$global_clock disable iff (r) b ##[1:2] $changing_gclk(v)) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic logic [7:0] trace [56] = '{
      8'b01101z00, 8'b01111z01, 8'b01101100, 8'b00010110, 8'b01101101, 8'b01110101, 8'b11101110,
      8'b011011z0, 8'b11111x01, 8'b00001101, 8'b01101x00, 8'b01100100, 8'b01111001, 8'b01110110,
      8'b01101x10, 8'b0110011z, 8'b01100z10, 8'b01111000, 8'b01111z11, 8'b00010100, 8'b01101010,
      8'b11101000, 8'b01111010, 8'b0110100x, 8'b01101111, 8'b01110011, 8'b0111111x, 8'b01100001,
      8'b011110z1, 8'b00001010, 8'b01110z11, 8'b11111011, 8'b01111100, 8'b01110100, 8'b01111011,
      8'b01111x01, 8'b0111100x, 8'b011110x0, 8'b111010z1, 8'b01110001, 8'b00011100, 8'b0110100x,
      8'b0110001x, 8'b01110z10, 8'b01101001, 8'b0111011x, 8'b01101001, 8'b01111010, 8'b000111xx,
      8'b011100z1, 8'b11110x10, 8'b00000011, 8'b000110z1, 8'b01101111, 8'b11111000, 8'b01101011};
    {b, a, v} = trace[0][3:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][7];
      if (i + 1 < $size(trace)) {b, a, v} <= trace[i + 1][3:0];
      g = trace[i][6]; c = trace[i][5]; #0 d = trace[i][4];
      #5 {g, c, d} = 0;
    end
  end
endmodule
