/*
:name: sva_clock_global_other_rose_gclk_interface
:description: the clock of a property, form global_other, in interface scope, against the Annex F oracle
:tags: proc assert
:type: simulation
:lrm: 1800-2023 9.4.2 14.13 14.14 16.5 16.9.3 16.9.4 16.16
:oracle: spec
:spec_check: ai
:fourstate: yes
:nondeterministic: no
:generator: gen_sva_clock_matrix.py@1
:top_module: top
:expected_stdout: @sva_clock_global_other_rose_gclk_interface.expected
*/
interface checks;
  logic clk = 0, clk2 = 0;
  logic [1:0] vec = 0;
  event e;
  bit a, b, c, en, r;
  int t;
  global clocking @(clk2); endclocking
  check: assert property (@(posedge clk) a |-> $rose_gclk(b)) $display("%0d pass", t);
    else $display("%0d fail", t);
  initial begin
    #10 t = 0; r = 0; en = 0; {a, b, c} <= 3'b000; clk2 = 1'bx;
    #10 t = 1; r = 0; en = 1; {a, b, c} <= 3'b001; clk2 = 1'b1;
    #10 t = 2; r = 0; en = 1; {a, b, c} <= 3'b110; clk2 = 1'b0;
    #10 t = 3; r = 0; en = 0; {a, b, c} <= 3'b011; clk2 = 1'b1;
    #10 t = 4; r = 0; en = 1; {a, b, c} <= 3'b101; clk = 1'b1;
    #10 t = 5; r = 0; en = 0; {a, b, c} <= 3'b101; clk = 1'bx;
    #10 t = 6; r = 0; en = 1; {a, b, c} <= 3'b011; clk = 1'b0;
    #10 t = 7; r = 0; en = 0; {a, b, c} <= 3'b010; clk2 = 1'bx;
    #10 t = 8; r = 0; en = 1; {a, b, c} <= 3'b100; -> e;
    #10 t = 9; r = 0; en = 1; {a, b, c} <= 3'b110; clk2 = 1'b0;
    #10 t = 10; r = 0; en = 1; {a, b, c} <= 3'b111; clk = 1'bx;
    #10 t = 11; r = 0; en = 0; {a, b, c} <= 3'b001; clk2 = 1'b1;
    #10 t = 12; r = 0; en = 1; {a, b, c} <= 3'b111; clk = 1'b1;
    #10 t = 13; r = 0; en = 1; {a, b, c} <= 3'b101; clk2 = 1'b0;
    #10 t = 14; r = 0; en = 1; {a, b, c} <= 3'b101; clk2 = 1'bx;
    #10 t = 15; r = 0; en = 1; {a, b, c} <= 3'b000; clk2 = 1'b1;
    #10 t = 16; r = 0; en = 1; {a, b, c} <= 3'b111; clk = 1'bx;
    #10 t = 17; r = 0; en = 0; {a, b, c} <= 3'b110; clk = 1'b0;
    #10 t = 18; r = 0; en = 0; {a, b, c} <= 3'b111; clk = 1'b1;
    #10 t = 19; r = 0; en = 1; {a, b, c} <= 3'b111; clk = 1'b0;
    #10 t = 20; r = 0; en = 0; {a, b, c} <= 3'b000; clk = 1'bx;
    #10 t = 21; r = 0; en = 0; {a, b, c} <= 3'b100; clk = 1'b1;
    #10 t = 22; r = 0; en = 1; {a, b, c} <= 3'b010; vec = 2'b11;
    #10 t = 23; r = 0; en = 0; {a, b, c} <= 3'b101; clk = 1'bx;
    #10 t = 24; r = 0; en = 0; {a, b, c} <= 3'b111; clk = 1'b1;
    #10 t = 25; r = 0; en = 1; {a, b, c} <= 3'b100; clk = 1'b0;
    #10 t = 26; r = 0; en = 1; {a, b, c} <= 3'b100; clk = 1'bx;
    #10 t = 27; r = 0; en = 1; {a, b, c} <= 3'b010; clk2 = 1'b0;
    #10 t = 28; r = 0; en = 1; {a, b, c} <= 3'b100; clk = 1'b0;
    #10 t = 29; r = 0; en = 0; {a, b, c} <= 3'b011; clk2 = 1'bx;
    #10 t = 30; r = 0; en = 0; {a, b, c} <= 3'b001; clk = 1'b1;
    #10 t = 31; r = 0; en = 0; {a, b, c} <= 3'b101; clk = 1'bx;
    #10 t = 32; r = 0; en = 1; {a, b, c} <= 3'b100; clk = 1'b0;
    #10 t = 33; r = 0; en = 0; {a, b, c} <= 3'b111; vec = 2'b10;
    #10 t = 34; r = 0; en = 1; {a, b, c} <= 3'b101; clk = 1'b1;
    #10 t = 35; r = 0; en = 1; {a, b, c} <= 3'b110; clk2 = 1'b0;
    #10 t = 36; r = 0; en = 1; {a, b, c} <= 3'b011; clk = 1'bx;
    #10 t = 37; r = 0; en = 0; {a, b, c} <= 3'b100; clk2 = 1'b1;
    #10 t = 38; r = 0; en = 0; {a, b, c} <= 3'b010; vec = 2'b0x;
    #10 t = 39; r = 0; en = 0; {a, b, c} <= 3'b101; clk2 = 1'bx;
    #10 t = 40; r = 0; en = 1; {a, b, c} <= 3'b011; clk = 1'b0;
    #10 t = 41; r = 0; en = 1; {a, b, c} <= 3'b010; clk = 1'b1;
    #10 t = 42; r = 0; en = 1; {a, b, c} <= 3'b011; clk = 1'b0;
    #10 t = 43; r = 0; en = 0; {a, b, c} <= 3'b110; clk2 = 1'b0;
    #10 t = 44; r = 0; en = 1; {a, b, c} <= 3'b101; clk2 = 1'bx;
    #10 t = 45; r = 0; en = 1; {a, b, c} <= 3'b100; clk = 1'bx;
    #10 t = 46; r = 0; en = 0; {a, b, c} <= 3'b100; clk = 1'b1;
    #10 t = 47; r = 0; en = 0; {a, b, c} <= 3'b011; clk2 = 1'b1;
    #10 t = 48; r = 0; en = 1; {a, b, c} <= 3'b010; clk = 1'b0;
    #10 t = 49; r = 0; en = 0; {a, b, c} <= 3'b101; clk2 = 1'b0;
    #10 t = 50; r = 0; en = 1; {a, b, c} <= 3'b001; clk2 = 1'b1;
    #10 t = 51; r = 0; en = 0; {a, b, c} <= 3'b101; clk = 1'b1;
    #10 t = 52; r = 0; en = 1; {a, b, c} <= 3'b111; clk2 = 1'bx;
    #10 t = 53; r = 0; en = 1; {a, b, c} <= 3'b010; clk = 1'bx;
    #10 t = 54; r = 0; en = 1; {a, b, c} <= 3'b100; clk = 1'b0;
    #10 t = 55; r = 0; en = 0; {a, b, c} <= 3'b100; clk2 = 1'b1;
    #10 t = 56; r = 0; en = 0; {a, b, c} <= 3'b111; clk = 1'b1;
    #10 t = 57; r = 0; en = 1; {a, b, c} <= 3'b011; clk2 = 1'b0;
    #10 t = 58; r = 0; en = 0; {a, b, c} <= 3'b100; clk = 1'bx;
    #10 t = 59; r = 0; en = 0; {a, b, c} <= 3'b110; clk = 1'b0;
  end
endinterface
module top;
  checks i();
endmodule
