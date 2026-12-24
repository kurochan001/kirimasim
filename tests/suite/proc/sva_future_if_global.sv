/*
:name: sva_future_if_global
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
:expected_stdout: @sva_future_if_global.expected
*/
module top;
  bit g, c, d, b, r;
  logic a;
  logic [1:0] v;
  int t;
  global clocking @(posedge g); endclocking
  assert property (@$global_clock if ($changing_gclk(v)) b else a) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic logic [7:0] trace [56] = '{
      8'b01101101, 8'b01100z01, 8'b0001110x, 8'b011000x1, 8'b01111011, 8'b011111x0, 8'b00001001,
      8'b01101110, 8'b01111110, 8'b01101001, 8'b00000000, 8'b011101x0, 8'b01111x00, 8'b011011z1,
      8'b00011101, 8'b00001z0z, 8'b01101000, 8'b000110x0, 8'b01101x11, 8'b01101001, 8'b0111110x,
      8'b000011z1, 8'b01101100, 8'b00011100, 8'b01111000, 8'b01110010, 8'b01111110, 8'b0111110z,
      8'b01101011, 8'b00001011, 8'b01101000, 8'b01100100, 8'b01101xxz, 8'b0000001x, 8'b01111z11,
      8'b01100101, 8'b01100011, 8'b00001011, 8'b01101101, 8'b011111z0, 8'b00010110, 8'b01101001,
      8'b01111zx0, 8'b0111111x, 8'b01101000, 8'b011000x0, 8'b01111110, 8'b00011110, 8'b00011000,
      8'b00001111, 8'b01101100, 8'b00010100, 8'b0000011z, 8'b011000x0, 8'b01101000, 8'b011110x1};
    {b, a, v} = trace[0][3:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][7];
      if (i + 1 < $size(trace)) {b, a, v} <= trace[i + 1][3:0];
      g = trace[i][6]; c = trace[i][5]; #0 d = trace[i][4];
      #5 {g, c, d} = 0;
    end
  end
endmodule
