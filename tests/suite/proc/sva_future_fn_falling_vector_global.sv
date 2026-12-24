/*
:name: sva_future_fn_falling_vector_global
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
:expected_stdout: @sva_future_fn_falling_vector_global.expected
*/
module top;
  bit g, c, d, b, r;
  logic a;
  logic [1:0] v;
  int t;
  global clocking @(posedge g); endclocking
  assert property (@$global_clock b |-> $falling_gclk(v)) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic logic [7:0] trace [56] = '{
      8'b01100z10, 8'b00001111, 8'b00001z10, 8'b01110z10, 8'b00001011, 8'b01101010, 8'b01110zz1,
      8'b011110x0, 8'b01111010, 8'b000001z1, 8'b01110101, 8'b01101z01, 8'b00011x1x, 8'b01101110,
      8'b01111001, 8'b0111000x, 8'b00001z10, 8'b01111000, 8'b01111x01, 8'b01111100, 8'b01101001,
      8'b01101000, 8'b01110010, 8'b01110011, 8'b01111x10, 8'b00010001, 8'b0001011z, 8'b01111x1z,
      8'b01111100, 8'b011011xx, 8'b00000z00, 8'b01100101, 8'b00010101, 8'b00001x1x, 8'b01110000,
      8'b01111111, 8'b00011001, 8'b01110z0x, 8'b0110011z, 8'b01101111, 8'b01111100, 8'b01111001,
      8'b01110101, 8'b0001110z, 8'b0110011z, 8'b0111000x, 8'b01111011, 8'b01101111, 8'b01101111,
      8'b01101x00, 8'b01111010, 8'b00001zz1, 8'b01100010, 8'b00000110, 8'b01111100, 8'b0111111x};
    {b, a, v} = trace[0][3:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][7];
      if (i + 1 < $size(trace)) {b, a, v} <= trace[i + 1][3:0];
      g = trace[i][6]; c = trace[i][5]; #0 d = trace[i][4];
      #5 {g, c, d} = 0;
    end
  end
endmodule
