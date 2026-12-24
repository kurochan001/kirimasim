/*
:name: pattern_predicate_clauses
:description: the clauses of a predicate from the left, an x in one of them, and one evaluation of the value
:tags: values
:type: simulation
:lrm: 1800-2023 11.4.11, 12.6.2, 12.6.3
:oracle: spec
:spec_check: ai
:fourstate: yes
:nondeterministic: no
:top_module: top
:expected_stdout: @pattern_predicate_clauses.expected
*/
typedef union tagged { void None; int Num; logic [3:0] Nib; } item_t;
module top;
  int calls;
  item_t it, other;
  logic u = 1'bx;
  function automatic item_t next(int n);
    calls++;
    return tagged Num (n);
  endfunction
  function automatic bit count(bit v);
    calls++;
    return v;
  endfunction
  initial begin
    if (next(4) matches tagged Num .n &&& n > 3 &&& count(1)) $display("yes %0d", n);
    else $display("no");
    $display("calls %0d", calls);
    calls = 0;
    // The second clause is not reached.
    if (next(2) matches tagged Num .n &&& n > 3 &&& count(1)) $display("yes %0d", n);
    else $display("no");
    $display("calls %0d", calls);
    // An x in a clause chooses else.
    it = tagged Nib 4'b1x00;
    if (it matches tagged Nib .n &&& n[2]) $display("yes");
    else $display("else");
    // Two values, and a name of the first in the second.
    it = tagged Num 7;
    other = tagged Num 8;
    if (it matches tagged Num .a &&& other matches tagged Num .b &&& b == a + 1)
      $display("follows %0d %0d", a, b);
    // ?: merges its sides when the predicate is x: 7 and 5 differ in one bit.
    $display("merged %b", u &&& it matches tagged Num .n ? 4'(it.Num) : 4'd5);
    // The name was not matched: it holds the default of int.
    $display("merged %b", u &&& it matches tagged Num .n ? 4'(n) : 4'd5);
    $display("chosen %0d", it matches tagged Num .n &&& n == 7 ? n + 1 : -1);
    $display("chosen %0d", it matches tagged Num .n &&& n == 8 ? n + 1 : -1);
  end
endmodule
