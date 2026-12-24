/*
:name: pattern_conditional_places
:description: a conditional operator and an if with a pattern have the value of the arm that the pattern selects, at every width and place
:tags: values
:type: simulation
:lrm: 1800-2023 6.24.1, 12.6, 12.6.2, 12.6.3
:oracle: spec
:spec_check: ai
:fourstate: yes
:nondeterministic: no
:top_module: top
:expected_stdout: @pattern_conditional_places.expected
*/
module top;
  int x = 5;
  logic one;
  int y;
  wire net_true = x matches 5 ? 1 : 0;
  logic declared = 1'(5 matches 5 ? 1 : 0);
  wire assigned, gated;
  assign assigned = x matches 5 ? 1 : 0;
  and g(gated, x matches 5 ? 1 : 0, 1'b1);

  function automatic int f(int v);
    return v matches 5 ? 10 : v matches 6 ? 20 : 30;
  endfunction
  class C;
    static function int m(int v);
      if (v matches 5) return 1;
      return 2;
    endfunction
  endclass

  task automatic show(string place);
    one = x matches 5 ? 1 : 0;
    $display("%s narrowed %b", place, one);
    one = x matches .* ? 0 : 2;
    $display("%s wildcard %b", place, one);
    one = x matches 5 &&& x == 5 ? 0 : 2;
    $display("%s and %b", place, one);
    one = x matches 5 &&& x == 4 ? 2 : 1;
    $display("%s and false %b", place, one);
    y = 1'(x matches 5 ? 1 : 0);  // The cast keeps the sign (6.24.1).
    $display("%s cast %0d", place, y);
    if (x matches 5) y = 7; else y = 8;
    $display("%s if %0d", place, y);
  endtask

  initial begin
    #1 show("match");
    $display("%b%b%b%b %0d %0d", net_true, declared, assigned, gated, f(x), C::m(x));
    x = 6;
    #1 show("other");
    $display("%b%b%b%b %0d %0d", net_true, declared, assigned, gated, f(x), C::m(x));
    fork
      y = x matches 6 ? 3 : 4;
    join
    $display("fork %0d", y);
  end
endmodule
