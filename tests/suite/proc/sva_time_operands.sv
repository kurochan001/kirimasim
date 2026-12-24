/*
:name: sva_time_operands
:description: $time and $stime in the Booleans, match items, conditions and function arguments of concurrent assertions, in the unit of the scope that holds them
:issue: 355
:tags: proc assert
:type: simulation
:lrm: 1800-2023 16.5.1 16.6 16.10 16.12 16.14.6 20.3.1 20.3.2
:oracle: spec
:spec_check: ai
:fourstate: no
:nondeterministic: no
:top_module: top
:expected_stdout: @sva_time_operands.expected
*/
`timescale 1ns/1ns
checker spaced(event clk, logic go);
  property gap; time last; @clk (go, last = $time) |=> $time - last == 10; endproperty
  check: assert property (gap) else $display("%0d late", $time);
endchecker

module top;
  bit clk, a = 1;
  function automatic bit early(input longint t); return t < 20; endfunction
  sequence second; @(posedge clk) $time == 15; endsequence

  boolean: cover property (@(posedge clk) $time > 20 ##1 $stime < 40)
    $display("%0d boolean", $time);
  called: cover property (@(posedge clk) early($time) && $countones($stime) == 2)
    $display("%0d called", $time);
  branch: assert property (@(posedge clk) if ($time > 30) a) else $display("%0d branch", $time);
  item: assert property (@(posedge clk) case ($time) 5, 15: 1'b1; 25: !a; default: 1'b1; endcase)
    else $display("%0d item", $time);
  spaced s(posedge clk, a);
  always @(posedge clk) begin
    // The time at which the assertion is evaluated, with the time kept from
    // where it is reached.
    automatic time at = $time;
    kept: cover property (##1 $time == at + 13) $display("%0d kept %0d", $time, at);
  end
  slow u(.clk, .a);
  initial @second $display("%0d second", $time);
  bounded: assert property (@(posedge clk) disable iff ($time < 30) ##1 $time == 48)
    $display("%0d bounded", $time); else $display("%0d not bounded", $time);
  task tick(int after);
    #after clk = 1;
    #3 clk = 0;
  endtask
  initial begin
    // At 5, 15, 25, 35, 48 and 58.
    tick(5); tick(7); tick(7); tick(7);
    a = 0;
    tick(10); tick(7);
  end
endmodule

`timescale 10ns/1ns
module slow(input bit clk, a);
  // Rounded to 10 ns.
  unit: cover property (@(posedge clk) $time == 5 || $stime == 6) $display("%0t unit", $time);
endmodule
