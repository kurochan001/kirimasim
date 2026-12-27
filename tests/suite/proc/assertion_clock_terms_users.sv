/*
:name: assertion_clock_terms_users
:description: a global clocking, a checker, expect, a drive and a procedural assertion clocked by expressions and sequences
:tags: proc assertion
:type: simulation
:lrm: 1800-2023 14.14 14.16 16.13.6 16.14.6 16.17 17.2
:oracle: spec
:spec_check: ai
:fourstate: yes
:nondeterministic: no
:top_module: top
:expected_stdout: @assertion_clock_terms_users.expected
*/
`timescale 1ns/1ns
// Procedural assertions, expect, clocking drives, global clocking, checkers.
checker chk(event c, logic v);
  int n;
  p: cover property (@c v) n++;
  final $display("%m %0d", n);
endchecker
module top;
  logic a = 0, b = 0, q; int n[6]; event e;
  global clocking @(a ^ b); endclocking
  clocking cb @(posedge (a | b)); output #0 q; input b; endclocking
  chk c1(posedge (a & b), a);
  sequence s; @(posedge a) 1; endsequence
  sequence s2; @(posedge (a & b)) 1; endsequence
  chk c2(s, 1);
  always @(posedge a) p0: cover property (@(posedge (a & b)) b) n[0]++;
  p1: cover property (@($global_clock) 1) n[1]++;
  p2: cover property (@(posedge (a & b)) s2.triggered) n[2]++;
  p3: cover sequence (@(e or s) 1) n[3]++;
  initial begin
    expect (@(posedge (a & b)) a) n[4]++;
    $display("%0t expect done", $time);
    @(cb) cb.q <= 1;
    #1 $display("%0t q %b", $time, q);
  end
  initial begin
    repeat (3) begin #5 a = 1; #1 b = 1; #1 a = 0; -> e; #1 b = 0; end
    #1 $display("%p", n);
    $finish;
  end
endmodule
