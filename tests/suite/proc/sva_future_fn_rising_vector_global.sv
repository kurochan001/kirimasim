/*
:name: sva_future_fn_rising_vector_global
:description: a function of the next global tick, against the Annex F oracle
:tags: proc assert
:type: simulation
:lrm: 1800-2023 14.14 16.9.4 F.5
:oracle: spec
:spec_check: ai
:fourstate: yes
:nondeterministic: no
:generator: gen_sva_future_matrix.py@1
:top_module: top
:expected_stdout: @sva_future_fn_rising_vector_global.expected
*/
module top;
  bit g, c, d, b, r;
  logic a;
  logic [1:0] v;
  int t;
  global clocking @(posedge g); endclocking
  assert property (@$global_clock b |-> $rising_gclk(v)) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic logic [7:0] trace [56] = '{
      8'b00001001, 8'b011011z1, 8'b01101011, 8'b00000110, 8'b01111z01, 8'b00011111, 8'b01110101,
      8'b01101011, 8'b01111100, 8'b011001x1, 8'b01111101, 8'b01101001, 8'b01101100, 8'b00001111,
      8'b01101z1x, 8'b01110011, 8'b0111110z, 8'b011111x0, 8'b011101z0, 8'b01111000, 8'b01100010,
      8'b01100011, 8'b01110011, 8'b00010000, 8'b00000010, 8'b00010000, 8'b01110100, 8'b01111x01,
      8'b00010111, 8'b01111z01, 8'b01111110, 8'b01111011, 8'b01100000, 8'b01111100, 8'b01101110,
      8'b01101111, 8'b01101101, 8'b01101x00, 8'b00011000, 8'b0110100z, 8'b01101100, 8'b01111z00,
      8'b01100000, 8'b0110100x, 8'b01101110, 8'b01101z01, 8'b00000110, 8'b01100xx1, 8'b01111101,
      8'b01110101, 8'b01101111, 8'b01110100, 8'b00011z1x, 8'b01101101, 8'b00001011, 8'b01111110};
    {b, a, v} = trace[0][3:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][7];
      if (i + 1 < $size(trace)) {b, a, v} <= trace[i + 1][3:0];
      g = trace[i][6]; c = trace[i][5]; #0 d = trace[i][4];
      #5 {g, c, d} = 0;
    end
  end
endmodule
