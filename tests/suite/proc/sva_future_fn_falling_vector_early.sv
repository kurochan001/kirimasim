/*
:name: sva_future_fn_falling_vector_early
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
:expected_stdout: @sva_future_fn_falling_vector_early.expected
*/
module top;
  bit g, c, d, b, r;
  logic a;
  logic [1:0] v;
  int t;
  global clocking @(posedge g); endclocking
  assert property (@(posedge c) b |-> $falling_gclk(v)) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic logic [7:0] trace [56] = '{
      8'b00000110, 8'b01111011, 8'b000110z0, 8'b01101110, 8'b01101z01, 8'b00001010, 8'b00100101,
      8'b00111z01, 8'b01011011, 8'b01001xx1, 8'b00110011, 8'b00011101, 8'b01000001, 8'b01101zz1,
      8'b0100001z, 8'b01101001, 8'b01111011, 8'b00110011, 8'b00011x1z, 8'b01110011, 8'b000110z0,
      8'b01001011, 8'b00011101, 8'b001111z0, 8'b01111010, 8'b01101000, 8'b011011z0, 8'b01011101,
      8'b01001100, 8'b01101011, 8'b01100x01, 8'b0011001x, 8'b011101x0, 8'b00110x01, 8'b010011z1,
      8'b00100000, 8'b011110z0, 8'b001111z1, 8'b00001z11, 8'b01100z00, 8'b00011z10, 8'b011011zz,
      8'b00110x01, 8'b01010110, 8'b01111z10, 8'b01111z10, 8'b01011z10, 8'b00101101, 8'b001111z0,
      8'b0100011x, 8'b01110110, 8'b01011110, 8'b00011xzz, 8'b0000101x, 8'b00101x0x, 8'b00111110};
    {b, a, v} = trace[0][3:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][7];
      if (i + 1 < $size(trace)) {b, a, v} <= trace[i + 1][3:0];
      c = trace[i][5]; g <= trace[i][6]; #0 d = trace[i][4];
      #5 {g, c, d} = 0;
    end
  end
endmodule
