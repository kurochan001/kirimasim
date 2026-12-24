/*
:name: sva_future_fn_future_not_late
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
:expected_stdout: @sva_future_fn_future_not_late.expected
*/
module top;
  bit g, c, d, b, r;
  logic a;
  logic [1:0] v;
  int t;
  global clocking @(posedge g); endclocking
  assert property (@(posedge c) b |-> !$future_gclk(a)) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic logic [7:0] trace [56] = '{
      8'b01010zz0, 8'b0000110x, 8'b0110101x, 8'b00010x0z, 8'b01011110, 8'b01110001, 8'b00000x01,
      8'b00101110, 8'b00101001, 8'b01011100, 8'b01110001, 8'b00111111, 8'b00001111, 8'b01011011,
      8'b01011010, 8'b01000010, 8'b001100xz, 8'b00100x10, 8'b00110010, 8'b01001z0z, 8'b0110110x,
      8'b01011001, 8'b01011010, 8'b00010000, 8'b01000011, 8'b0001011z, 8'b00110000, 8'b01001111,
      8'b0101011z, 8'b001010x0, 8'b00101001, 8'b00011x01, 8'b01111001, 8'b00101x00, 8'b01100010,
      8'b01000010, 8'b01111100, 8'b01111000, 8'b01110001, 8'b01010110, 8'b00001010, 8'b00011000,
      8'b0110010z, 8'b00001101, 8'b0000111z, 8'b00001001, 8'b00011010, 8'b01101110, 8'b00100011,
      8'b00011110, 8'b0010100x, 8'b01000010, 8'b01110110, 8'b00001z10, 8'b00100101, 8'b00101000};
    {b, a, v} = trace[0][3:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][7];
      if (i + 1 < $size(trace)) {b, a, v} <= trace[i + 1][3:0];
      g = trace[i][6]; c <= trace[i][5]; #0 d = trace[i][4];
      #5 {g, c, d} = 0;
    end
  end
endmodule
