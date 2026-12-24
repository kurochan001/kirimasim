/*
:name: sva_future_assume_global
:description: an assumption with a function of the next global tick, against the Annex F oracle
:tags: proc assert
:type: simulation
:lrm: 1800-2023 14.14 16.9.4 F.5
:oracle: spec
:spec_check: ai
:fourstate: yes
:nondeterministic: no
:generator: gen_sva_future_matrix.py@1
:top_module: top
:expected_stdout: @sva_future_assume_global.expected
*/
module top;
  bit g, c, d, b, r;
  logic a;
  logic [1:0] v;
  int t;
  global clocking @(posedge g); endclocking
  assume property (@$global_clock b |=> $changing_gclk(v)) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic logic [7:0] trace [56] = '{
      8'b01111010, 8'b00001001, 8'b01111010, 8'b01111001, 8'b0000010z, 8'b011101xx, 8'b0001000x,
      8'b01101110, 8'b01101110, 8'b01111010, 8'b01111110, 8'b01101101, 8'b00001110, 8'b01100011,
      8'b0110111x, 8'b01111111, 8'b01110001, 8'b011100xz, 8'b01101010, 8'b00011100, 8'b0110010z,
      8'b01101001, 8'b01110000, 8'b011100z1, 8'b01101011, 8'b01101110, 8'b000111zz, 8'b01101x10,
      8'b01111111, 8'b00001101, 8'b00001001, 8'b01100zz0, 8'b01111101, 8'b01100100, 8'b00010011,
      8'b01110x01, 8'b00001010, 8'b01100110, 8'b0111001z, 8'b0111101z, 8'b01100011, 8'b00011010,
      8'b00001x0x, 8'b01101010, 8'b01111z0x, 8'b01110101, 8'b011110x0, 8'b011110x1, 8'b01110x00,
      8'b01111000, 8'b01101110, 8'b01111011, 8'b01111z11, 8'b011110x0, 8'b01110011, 8'b01111011};
    {b, a, v} = trace[0][3:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][7];
      if (i + 1 < $size(trace)) {b, a, v} <= trace[i + 1][3:0];
      g = trace[i][6]; c = trace[i][5]; #0 d = trace[i][4];
      #5 {g, c, d} = 0;
    end
  end
endmodule
