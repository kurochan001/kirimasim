/*
:name: checker_procedure_program_fixed_next_nested
:description: an assertion of a checker (nested) in a procedure, form program, operands fixed, against a model of the queue and the Annex F oracle
:tags: proc assert
:type: simulation
:lrm: 1800-2023 9.2.2.2.1 16.14.6 16.14.6.1 17.3
:oracle: spec
:spec_check: ai
:fourstate: no
:nondeterministic: no
:generator: gen_procedural_assertion_matrix.py@1
:top_module: top
:expected_stdout: @checker_procedure_program_fixed_next_nested.expected
*/
checker watch(untyped x, untyped y, untyped t, event tick = $inferred_clock, untyped off = $inferred_disable);
  check: assert property (@(tick) x |=> y)
    $display("%0d pass", t);
    else $display("%0d fail", t);
endchecker
checker outer(untyped x, untyped y, untyped t, event tick = $inferred_clock, untyped off = $inferred_disable);
  watch w(x, y, t, tick, off);
endchecker
package data;
  bit clk, en, r;
  bit [3:0] a, b;
  bit [1:0] sel;
  int t, n;
endpackage
program checks;
  import data::*;
  initial forever @(posedge clk) if (en)
    outer c(.x(a[1]), .y(b[1]), .t(t), .tick(posedge clk));
endprogram
module top;
  import data::*;
  checks i();
  initial begin
    #4 t = 0; r = 0; {a, b, sel, en} = 11'b0000_0011_00_0; #3 clk = 1; #3 clk = 0;
    #4 t = 1; r = 0; {a, b, sel, en} = 11'b0110_0111_00_0; #3 clk = 1; #3 clk = 0;
    #4 t = 2; r = 0; {a, b, sel, en} = 11'b0110_0110_11_0; #3 clk = 1; #3 clk = 0;
    #4 t = 3; r = 0; {a, b, sel, en} = 11'b1010_0110_01_0; #3 clk = 1; #3 clk = 0;
    #4 t = 4; r = 0; {a, b, sel, en} = 11'b1010_1101_01_0; #3 clk = 1; #3 clk = 0;
    #4 t = 5; r = 0; {a, b, sel, en} = 11'b1010_1101_01_0; #3 clk = 1; #3 clk = 0;
    #4 t = 6; r = 0; {a, b, sel, en} = 11'b0111_1100_10_0; #3 clk = 1; #3 clk = 0;
    #4 t = 7; r = 0; {a, b, sel, en} = 11'b0111_0111_11_0; #3 clk = 1; #3 clk = 0;
    #4 t = 8; r = 0; {a, b, sel, en} = 11'b0001_0111_10_0; #3 clk = 1; #3 clk = 0;
    #4 t = 9; r = 0; {a, b, sel, en} = 11'b0000_1101_10_0; #3 clk = 1; #3 clk = 0;
    #4 t = 10; r = 0; {a, b, sel, en} = 11'b1001_1100_00_1; #3 clk = 1; #3 clk = 0;
    #4 t = 11; r = 0; {a, b, sel, en} = 11'b1001_0010_00_1; #3 clk = 1; #3 clk = 0;
    #4 t = 12; r = 0; {a, b, sel, en} = 11'b0101_0001_11_1; #3 clk = 1; #3 clk = 0;
    #4 t = 13; r = 0; {a, b, sel, en} = 11'b0111_0101_00_0; #3 clk = 1; #3 clk = 0;
    #4 t = 14; r = 0; {a, b, sel, en} = 11'b1110_0101_00_0; #3 clk = 1; #3 clk = 0;
    #4 t = 15; r = 0; {a, b, sel, en} = 11'b0110_0111_11_0; #3 clk = 1; #3 clk = 0;
    #4 t = 16; r = 0; {a, b, sel, en} = 11'b0010_1100_00_0; #3 clk = 1; #3 clk = 0;
    #4 t = 17; r = 0; {a, b, sel, en} = 11'b0010_1000_00_0; #3 clk = 1; #3 clk = 0;
    #4 t = 18; r = 0; {a, b, sel, en} = 11'b1100_0001_00_1; #3 clk = 1; #3 clk = 0;
    #4 t = 19; r = 0; {a, b, sel, en} = 11'b1111_0110_10_0; #3 clk = 1; #3 clk = 0;
    #4 t = 20; r = 0; {a, b, sel, en} = 11'b1001_0110_01_0; #3 clk = 1; #3 clk = 0;
    #4 t = 21; r = 0; {a, b, sel, en} = 11'b1001_0110_01_1; #3 clk = 1; #3 clk = 0;
    #4 t = 22; r = 0; {a, b, sel, en} = 11'b1100_1000_01_1; #3 clk = 1; #3 clk = 0;
    #4 t = 23; r = 0; {a, b, sel, en} = 11'b1101_1000_10_0; #3 clk = 1; #3 clk = 0;
    #4 t = 24; r = 0; {a, b, sel, en} = 11'b1000_0100_10_1; #3 clk = 1; #3 clk = 0;
    #4 t = 25; r = 0; {a, b, sel, en} = 11'b0100_1001_00_1; #3 clk = 1; #3 clk = 0;
    #4 t = 26; r = 0; {a, b, sel, en} = 11'b0100_1001_10_1; #3 clk = 1; #3 clk = 0;
    #4 t = 27; r = 0; {a, b, sel, en} = 11'b0100_0110_10_0; #3 clk = 1; #3 clk = 0;
    #4 t = 28; r = 0; {a, b, sel, en} = 11'b1010_1011_10_0; #3 clk = 1; #3 clk = 0;
    #4 t = 29; r = 0; {a, b, sel, en} = 11'b1001_1011_00_0; #3 clk = 1; #3 clk = 0;
    #4 t = 30; r = 0; {a, b, sel, en} = 11'b1101_1011_00_0; #3 clk = 1; #3 clk = 0;
    #4 t = 31; r = 0; {a, b, sel, en} = 11'b1101_1011_01_0; #3 clk = 1; #3 clk = 0;
    #4 t = 32; r = 0; {a, b, sel, en} = 11'b1101_0011_10_0; #3 clk = 1; #3 clk = 0;
    #4 t = 33; r = 0; {a, b, sel, en} = 11'b0010_0011_10_0; #3 clk = 1; #3 clk = 0;
    #4 t = 34; r = 0; {a, b, sel, en} = 11'b0010_1010_10_0; #3 clk = 1; #3 clk = 0;
    #4 t = 35; r = 0; {a, b, sel, en} = 11'b1000_0011_00_1; #3 clk = 1; #3 clk = 0;
    #4 t = 36; r = 0; {a, b, sel, en} = 11'b1000_1110_00_1; #3 clk = 1; #3 clk = 0;
    #4 t = 37; r = 0; {a, b, sel, en} = 11'b0111_1010_01_0; #3 clk = 1; #3 clk = 0;
    #4 t = 38; r = 0; {a, b, sel, en} = 11'b0110_1010_01_0; #3 clk = 1; #3 clk = 0;
    #4 t = 39; r = 0; {a, b, sel, en} = 11'b0101_1010_01_0; #3 clk = 1; #3 clk = 0;
    $finish;
  end
endmodule
