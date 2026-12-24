/*
:name: sva_future_named_late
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
:expected_stdout: @sva_future_named_late.expected
*/
module top;
  bit g, c, d, b, r;
  logic a;
  logic [1:0] v;
  int t;
  global clocking @(posedge g); endclocking
  property p(x, y); x |=> $changing_gclk(y); endproperty
  assert property (@(posedge c) p(b, v)) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic logic [7:0] trace [56] = '{
      8'b0111111x, 8'b00000001, 8'b0101100z, 8'b01110001, 8'b00111100, 8'b0101101x, 8'b01101101,
      8'b010111x1, 8'b001010x1, 8'b0001110z, 8'b01001010, 8'b0010110x, 8'b00001x1z, 8'b01001111,
      8'b01111000, 8'b00111x11, 8'b011000xz, 8'b000111zx, 8'b011111x0, 8'b01101011, 8'b00001001,
      8'b00011111, 8'b00110100, 8'b0001111x, 8'b00101011, 8'b00100110, 8'b00101010, 8'b01100x01,
      8'b01000001, 8'b00101001, 8'b0000101x, 8'b01010101, 8'b00011101, 8'b01111100, 8'b00011001,
      8'b01001001, 8'b00011111, 8'b00101100, 8'b00000010, 8'b01110110, 8'b01001x01, 8'b011110z0,
      8'b01101111, 8'b00001xxz, 8'b01001011, 8'b01010100, 8'b01011x10, 8'b01001100, 8'b01111100,
      8'b01001x11, 8'b0011110x, 8'b01110011, 8'b00000000, 8'b00011101, 8'b00110101, 8'b00110x01};
    {b, a, v} = trace[0][3:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][7];
      if (i + 1 < $size(trace)) {b, a, v} <= trace[i + 1][3:0];
      g = trace[i][6]; c <= trace[i][5]; #0 d = trace[i][4];
      #5 {g, c, d} = 0;
    end
  end
endmodule
