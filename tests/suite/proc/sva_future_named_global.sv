/*
:name: sva_future_named_global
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
:expected_stdout: @sva_future_named_global.expected
*/
module top;
  bit g, c, d, b, r;
  logic a;
  logic [1:0] v;
  int t;
  global clocking @(posedge g); endclocking
  property p(x, y); x |=> $changing_gclk(y); endproperty
  assert property (@$global_clock p(b, v)) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic logic [7:0] trace [56] = '{
      8'b01101100, 8'b011011z0, 8'b01111000, 8'b00011x1z, 8'b01101zzz, 8'b01111100, 8'b01110011,
      8'b0111101x, 8'b00001x10, 8'b01101x11, 8'b01111000, 8'b00011011, 8'b01101100, 8'b01100111,
      8'b01110110, 8'b0110110z, 8'b00011110, 8'b01110011, 8'b01101110, 8'b01101110, 8'b01110x01,
      8'b01111101, 8'b01101010, 8'b01100z10, 8'b01100101, 8'b01101101, 8'b000011x0, 8'b01101101,
      8'b01111100, 8'b011001x1, 8'b00001001, 8'b00011x10, 8'b01101101, 8'b01101010, 8'b01100100,
      8'b01101zx0, 8'b00001101, 8'b011010z0, 8'b0111100x, 8'b01111100, 8'b00011000, 8'b0110101x,
      8'b011111z1, 8'b011010x1, 8'b01101111, 8'b00011111, 8'b01110111, 8'b0001100z, 8'b01101x00,
      8'b01111x11, 8'b011110x1, 8'b01101100, 8'b01101110, 8'b01101010, 8'b00010011, 8'b00000011};
    {b, a, v} = trace[0][3:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][7];
      if (i + 1 < $size(trace)) {b, a, v} <= trace[i + 1][3:0];
      g = trace[i][6]; c = trace[i][5]; #0 d = trace[i][4];
      #5 {g, c, d} = 0;
    end
  end
endmodule
