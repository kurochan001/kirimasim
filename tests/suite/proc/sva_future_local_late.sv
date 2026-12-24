/*
:name: sva_future_local_late
:description: a local variable beside a function of the next global tick, against the Annex F oracle
:tags: proc assert
:type: simulation
:lrm: 1800-2023 14.14 16.9.4 F.5
:oracle: spec
:spec_check: ai
:fourstate: yes
:nondeterministic: no
:generator: gen_sva_future_matrix.py@1
:top_module: top
:expected_stdout: @sva_future_local_late.expected
*/
module top;
  bit g, c, d, b, r;
  logic a;
  logic [1:0] v;
  int t;
  global clocking @(posedge g); endclocking
  property l; logic [1:0] w = v; b ##1 $future_gclk(v) === w; endproperty
  assert property (@(posedge c) l) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic logic [7:0] trace [56] = '{
      8'b01111011, 8'b01111011, 8'b00111101, 8'b00101z11, 8'b00110101, 8'b01001100, 8'b01101xx1,
      8'b01010001, 8'b00101100, 8'b0000110x, 8'b00100101, 8'b00011010, 8'b00101x11, 8'b00111z01,
      8'b00111x00, 8'b01011110, 8'b01001111, 8'b01001000, 8'b00111z01, 8'b0110111x, 8'b01101xx1,
      8'b00101110, 8'b01001101, 8'b00110101, 8'b00001z11, 8'b00111010, 8'b00011101, 8'b01011111,
      8'b011111x1, 8'b01110110, 8'b01100111, 8'b01101111, 8'b0001011x, 8'b0010111z, 8'b00101101,
      8'b00110101, 8'b00111z1z, 8'b00111z00, 8'b00011011, 8'b00000zxx, 8'b01110010, 8'b01101010,
      8'b01011011, 8'b01010111, 8'b00101z0x, 8'b01101xxz, 8'b00000100, 8'b01001101, 8'b0000011x,
      8'b01101x00, 8'b00111000, 8'b00101110, 8'b01111001, 8'b000010x1, 8'b00111110, 8'b00111100};
    {b, a, v} = trace[0][3:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][7];
      if (i + 1 < $size(trace)) {b, a, v} <= trace[i + 1][3:0];
      g = trace[i][6]; c <= trace[i][5]; #0 d = trace[i][4];
      #5 {g, c, d} = 0;
    end
  end
endmodule
