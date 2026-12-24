/*
:name: pattern_names_in_processes
:description: each execution of a statement has its own names of a pattern, which the processes it starts keep
:tags: values
:type: simulation
:lrm: 1800-2023 6.21, 9.3.2, 12.6.1, 12.6.2
:oracle: spec
:spec_check: ai
:fourstate: no
:nondeterministic: no
:top_module: top
:expected_stdout: @pattern_names_in_processes.expected
*/
module top;
  typedef union tagged { int Num; string Text; struct { int a, b; } Two; } item_t;
  item_t items[4];
  initial begin
    items[0] = tagged Num 3;
    items[1] = tagged Text "abc";
    items[2] = tagged Num 1;
    items[3] = tagged Two '{5, 6};
    foreach (items[k]) begin
      case (items[k]) matches
        tagged Num .n: fork begin #n; $display("num %0d at %0t", n, $time); end join_none
        tagged Text .s: fork begin #2; $display("text %s", s); end join_none
        tagged Two .t: fork begin #4; $display("two %0d %0d", t.a, t.b); end join_none
      endcase
      if (items[k] matches tagged Num .n &&& n > 0)
        fork begin #(10 + n); $display("again %0d", n); end join_none
    end
    // The value that was matched does not follow the variable.
    items[0] = tagged Num 100;
    case (items[2]) matches
      tagged Num .n: begin
        items[2] = tagged Num 50;
        $display("matched %0d, now %0d", n, items[2].Num);
        n++;
        $display("%0d", n);
      end
    endcase
    wait fork;
  end
endmodule
