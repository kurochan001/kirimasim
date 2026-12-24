/*
:name: sva_expect_program_delay_block_aligned
:description: an expect in place program, property delay, clock block, against the Annex F oracle
:tags: proc assert
:type: simulation
:lrm: 1800-2023 16.17 14.12 14.13
:oracle: spec
:spec_check: ai
:fourstate: no
:nondeterministic: no
:generator: gen_expect_matrix.py@1
:top_module: top
:expected_stdout: @sva_expect_program_delay_block_aligned.expected
*/
package data;
  bit clk;
  bit [1:0] a, b;
  event e, never;
  int t;
endpackage
program checks;
  import data::*;
  clocking cb @(posedge clk); endclocking
  initial forever begin
      @(cb);
      expect (@(cb) a[0] ##1 b[0])
        $display("%0d pass", t);
        else $display("%0d fail", t);
      $display("%0d next", t);
  end
endprogram
module top;
  import data::*;
  checks i();
  initial begin
    #4 t = 0; a = 1; b = 0; #3 clk = 1; -> e; #3 clk = 0;
    #4 t = 1; a = 1; b = 3; #3 clk = 1; -> e; #3 clk = 0;
    #4 t = 2; a = 3; b = 2; #3 clk = 1; -> e; #3 clk = 0;
    #4 t = 3; a = 0; b = 0; #3 clk = 1; -> e; #3 clk = 0;
    #4 t = 4; a = 2; b = 2; #3 clk = 1; -> e; #3 clk = 0;
    #4 t = 5; a = 3; b = 3; #3 clk = 1; -> e; #3 clk = 0;
    #4 t = 6; a = 3; b = 2; #3 clk = 1; -> e; #3 clk = 0;
    #4 t = 7; a = 0; b = 0; #3 clk = 1; -> e; #3 clk = 0;
    #4 t = 8; a = 1; b = 0; #3 clk = 1; -> e; #3 clk = 0;
    #4 t = 9; a = 2; b = 3; #3 clk = 1; -> e; #3 clk = 0;
    #4 t = 10; a = 0; b = 3; #3 clk = 1; -> e; #3 clk = 0;
    #4 t = 11; a = 2; b = 2; #3 clk = 1; -> e; #3 clk = 0;
    #4 t = 12; a = 2; b = 2; #3 clk = 1; -> e; #3 clk = 0;
    #4 t = 13; a = 1; b = 1; #3 clk = 1; -> e; #3 clk = 0;
    #4 t = 14; a = 0; b = 0; #3 clk = 1; -> e; #3 clk = 0;
    #4 t = 15; a = 3; b = 3; #3 clk = 1; -> e; #3 clk = 0;
    #4 t = 16; a = 1; b = 1; #3 clk = 1; -> e; #3 clk = 0;
    #4 t = 17; a = 2; b = 2; #3 clk = 1; -> e; #3 clk = 0;
    #4 t = 18; a = 0; b = 1; #3 clk = 1; -> e; #3 clk = 0;
    #4 t = 19; a = 1; b = 3; #3 clk = 1; -> e; #3 clk = 0;
    #4 t = 20; a = 3; b = 3; #3 clk = 1; -> e; #3 clk = 0;
    #4 t = 21; a = 1; b = 1; #3 clk = 1; -> e; #3 clk = 0;
    #4 t = 22; a = 3; b = 1; #3 clk = 1; -> e; #3 clk = 0;
    #4 t = 23; a = 3; b = 3; #3 clk = 1; -> e; #3 clk = 0;
    #4 t = 24; a = 2; b = 2; #3 clk = 1; -> e; #3 clk = 0;
    #4 t = 25; a = 2; b = 2; #3 clk = 1; -> e; #3 clk = 0;
    #4 t = 26; a = 3; b = 0; #3 clk = 1; -> e; #3 clk = 0;
    #4 t = 27; a = 2; b = 3; #3 clk = 1; -> e; #3 clk = 0;
    #4 t = 28; a = 3; b = 0; #3 clk = 1; -> e; #3 clk = 0;
    #4 t = 29; a = 1; b = 0; #3 clk = 1; -> e; #3 clk = 0;
    #4 t = 30; a = 3; b = 2; #3 clk = 1; -> e; #3 clk = 0;
    #4 t = 31; a = 1; b = 3; #3 clk = 1; -> e; #3 clk = 0;
    #4 t = 32; a = 2; b = 3; #3 clk = 1; -> e; #3 clk = 0;
    #4 t = 33; a = 3; b = 0; #3 clk = 1; -> e; #3 clk = 0;
    #4 t = 34; a = 3; b = 3; #3 clk = 1; -> e; #3 clk = 0;
    #4 t = 35; a = 2; b = 2; #3 clk = 1; -> e; #3 clk = 0;
    #4 t = 36; a = 0; b = 3; #3 clk = 1; -> e; #3 clk = 0;
    #4 t = 37; a = 2; b = 0; #3 clk = 1; -> e; #3 clk = 0;
    #4 t = 38; a = 3; b = 0; #3 clk = 1; -> e; #3 clk = 0;
    #4 t = 39; a = 2; b = 2; #3 clk = 1; -> e; #3 clk = 0;
    #4 t = 40; a = 1; b = 2; #3 clk = 1; -> e; #3 clk = 0;
    #4 t = 41; a = 1; b = 3; #3 clk = 1; -> e; #3 clk = 0;
    #4 t = 42; a = 2; b = 0; #3 clk = 1; -> e; #3 clk = 0;
    #4 t = 43; a = 3; b = 1; #3 clk = 1; -> e; #3 clk = 0;
    #4 t = 44; a = 0; b = 3; #3 clk = 1; -> e; #3 clk = 0;
    #4 t = 45; a = 3; b = 3; #3 clk = 1; -> e; #3 clk = 0;
    #4 t = 46; a = 3; b = 2; #3 clk = 1; -> e; #3 clk = 0;
    #4 t = 47; a = 2; b = 3; #3 clk = 1; -> e; #3 clk = 0;
    #4 t = 48; a = 1; b = 3; #3 clk = 1; -> e; #3 clk = 0;
    #4 t = 49; a = 3; b = 3; #3 clk = 1; -> e; #3 clk = 0;
    #4 t = 50; a = 2; b = 3; #3 clk = 1; -> e; #3 clk = 0;
    #4 t = 51; a = 0; b = 1; #3 clk = 1; -> e; #3 clk = 0;
    #4 t = 52; a = 3; b = 1; #3 clk = 1; -> e; #3 clk = 0;
    #4 t = 53; a = 2; b = 3; #3 clk = 1; -> e; #3 clk = 0;
    #4 t = 54; a = 1; b = 2; #3 clk = 1; -> e; #3 clk = 0;
    #4 t = 55; a = 3; b = 1; #3 clk = 1; -> e; #3 clk = 0;
    #4 t = 56; a = 1; b = 3; #3 clk = 1; -> e; #3 clk = 0;
    #4 t = 57; a = 2; b = 2; #3 clk = 1; -> e; #3 clk = 0;
    #4 t = 58; a = 2; b = 2; #3 clk = 1; -> e; #3 clk = 0;
    #4 t = 59; a = 2; b = 1; #3 clk = 1; -> e; #3 clk = 0;
    $finish;
  end
endmodule
