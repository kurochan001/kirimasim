/*
:name: sva_future_eventually_late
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
:expected_stdout: @sva_future_eventually_late.expected
*/
module top;
  bit g, c, d, b, r;
  logic a;
  logic [1:0] v;
  int t;
  global clocking @(posedge g); endclocking
  assert property (@(posedge c) s_eventually $changing_gclk(v)) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic logic [7:0] trace [56] = '{
      8'b01110100, 8'b0100010z, 8'b00111x01, 8'b0101101x, 8'b01001x01, 8'b01101001, 8'b01111110,
      8'b01101010, 8'b01111111, 8'b00010100, 8'b01101001, 8'b01010111, 8'b01101001, 8'b00011111,
      8'b01001011, 8'b00001001, 8'b01110111, 8'b010100x0, 8'b00101x00, 8'b01101111, 8'b01101011,
      8'b00101z01, 8'b01101111, 8'b011110z0, 8'b01101011, 8'b01101100, 8'b00111zz1, 8'b0011000x,
      8'b01101110, 8'b01101111, 8'b010010z1, 8'b01110x10, 8'b001110x1, 8'b01100011, 8'b00101100,
      8'b01110z10, 8'b01000101, 8'b010110x0, 8'b01101100, 8'b01011111, 8'b01001101, 8'b00001010,
      8'b01101111, 8'b01101100, 8'b0111111z, 8'b01000001, 8'b00001110, 8'b01100110, 8'b01011101,
      8'b0010101z, 8'b00111011, 8'b01001101, 8'b0101101z, 8'b00001x11, 8'b00111110, 8'b00100001};
    {b, a, v} = trace[0][3:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][7];
      if (i + 1 < $size(trace)) {b, a, v} <= trace[i + 1][3:0];
      g = trace[i][6]; c <= trace[i][5]; #0 d = trace[i][4];
      #5 {g, c, d} = 0;
    end
  end
endmodule
