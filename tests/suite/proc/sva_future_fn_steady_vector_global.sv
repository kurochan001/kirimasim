/*
:name: sva_future_fn_steady_vector_global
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
:expected_stdout: @sva_future_fn_steady_vector_global.expected
*/
module top;
  bit g, c, d, b, r;
  logic a;
  logic [1:0] v;
  int t;
  global clocking @(posedge g); endclocking
  assert property (@$global_clock b |-> $steady_gclk(v)) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic logic [7:0] trace [56] = '{
      8'b01101100, 8'b00011001, 8'b01110110, 8'b01111001, 8'b01110110, 8'b00001011, 8'b011011xx,
      8'b01100x11, 8'b0110001z, 8'b01111101, 8'b01101x0x, 8'b01100110, 8'b00001100, 8'b00010100,
      8'b01111111, 8'b011111x0, 8'b0111100z, 8'b00001010, 8'b01101100, 8'b01110x01, 8'b0111110z,
      8'b01111100, 8'b01101x01, 8'b00001z0x, 8'b00011010, 8'b01111z10, 8'b01110001, 8'b011011x0,
      8'b01101100, 8'b00001110, 8'b01111111, 8'b01111001, 8'b01101zz1, 8'b0001000z, 8'b01111010,
      8'b01111z01, 8'b01101001, 8'b01101100, 8'b01110110, 8'b00011010, 8'b0110011x, 8'b01111001,
      8'b011001x0, 8'b011100z0, 8'b0001101z, 8'b01110110, 8'b01111110, 8'b00011010, 8'b01100010,
      8'b01111111, 8'b00001100, 8'b01100011, 8'b011111zx, 8'b01110z01, 8'b01111001, 8'b01111110};
    {b, a, v} = trace[0][3:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][7];
      if (i + 1 < $size(trace)) {b, a, v} <= trace[i + 1][3:0];
      g = trace[i][6]; c = trace[i][5]; #0 d = trace[i][4];
      #5 {g, c, d} = 0;
    end
  end
endmodule
