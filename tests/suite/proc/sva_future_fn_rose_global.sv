/*
:name: sva_future_fn_rose_global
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
:expected_stdout: @sva_future_fn_rose_global.expected
*/
module top;
  bit g, c, d, b, r;
  logic a;
  logic [1:0] v;
  int t;
  global clocking @(posedge g); endclocking
  assert property (@$global_clock b |-> $rose(b) || $falling_gclk(b)) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    automatic logic [7:0] trace [56] = '{
      8'b01101010, 8'b00001110, 8'b01101x01, 8'b01110111, 8'b011110z1, 8'b0110110x, 8'b01111111,
      8'b00010x1z, 8'b00001101, 8'b01111100, 8'b0110001x, 8'b01101z01, 8'b01111000, 8'b01100101,
      8'b01100100, 8'b0110001x, 8'b01110x01, 8'b00010000, 8'b00001000, 8'b01110111, 8'b01111001,
      8'b01111z00, 8'b01101101, 8'b01101z00, 8'b011110x1, 8'b000010zz, 8'b01100110, 8'b01100100,
      8'b01110xxx, 8'b01110010, 8'b0110100x, 8'b01101z01, 8'b01101001, 8'b00001110, 8'b0111011x,
      8'b00001111, 8'b01111000, 8'b01110z00, 8'b011100xz, 8'b01101010, 8'b01100101, 8'b01100000,
      8'b0111010z, 8'b01110111, 8'b011010z0, 8'b01111001, 8'b01110010, 8'b01110100, 8'b01101111,
      8'b01111x1z, 8'b011110x0, 8'b0001111x, 8'b01101x00, 8'b011011x1, 8'b01110x10, 8'b00001100};
    {b, a, v} = trace[0][3:0];
    foreach (trace[i]) begin
      #5 t = i; r = trace[i][7];
      if (i + 1 < $size(trace)) {b, a, v} <= trace[i + 1][3:0];
      g = trace[i][6]; c = trace[i][5]; #0 d = trace[i][4];
      #5 {g, c, d} = 0;
    end
  end
endmodule
