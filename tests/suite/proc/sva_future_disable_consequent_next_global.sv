/*
:name: sva_future_disable_consequent_next_global
:description: a disable condition between the ticks, against the Annex F oracle
:tags: proc assert
:type: simulation
:lrm: 1800-2023 14.14 16.9.4 F.5
:oracle: spec
:spec_check: ai
:fourstate: yes
:nondeterministic: no
:generator: gen_sva_future_matrix.py@1
:top_module: top
:expected_stdout: @sva_future_disable_consequent_next_global.expected
*/
module top;
  bit g, c, d, b, r;
  logic a;
  logic [1:0] v;
  int t;
  global clocking @(posedge g); endclocking
  assert property (@$global_clock disable iff (r) b |=> $changing_gclk(v)) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic logic [7:0] trace [56] = '{
      8'b00011111, 8'b00010100, 8'b00010011, 8'b000100x1, 8'b01101101, 8'b01101011, 8'b01101100,
      8'b01100010, 8'b011000x1, 8'b11111010, 8'b11101z0x, 8'b00001000, 8'b011011x1, 8'b01111100,
      8'b011110x0, 8'b01101111, 8'b01110110, 8'b01111101, 8'b01110010, 8'b011110x0, 8'b11110101,
      8'b00001011, 8'b11100101, 8'b00011000, 8'b11110111, 8'b01101000, 8'b0110101z, 8'b0110100x,
      8'b01100100, 8'b00001000, 8'b01111100, 8'b01100011, 8'b01101110, 8'b01111101, 8'b00010111,
      8'b00011z11, 8'b011011z0, 8'b011010xx, 8'b01111z0x, 8'b0110101x, 8'b01101010, 8'b01101011,
      8'b01111010, 8'b00010010, 8'b00011101, 8'b01111100, 8'b1111111z, 8'b01100011, 8'b01101000,
      8'b0111101z, 8'b011100zz, 8'b0110100x, 8'b011100x1, 8'b11101z0z, 8'b011111z1, 8'b01101101};
    {b, a, v} = trace[0][3:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][7];
      if (i + 1 < $size(trace)) {b, a, v} <= trace[i + 1][3:0];
      g = trace[i][6]; c = trace[i][5]; #0 d = trace[i][4];
      #5 {g, c, d} = 0;
    end
  end
endmodule
