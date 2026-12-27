/*
:name: covergroup_without_items
:description: a covergroup without points has a zero denominator
:tags: proc coverage
:type: simulation
:lrm: 1800-2023 19.11
:oracle: spec
:spec_check: ai
:fourstate: no
:nondeterministic: no
:top_module: top
:expected_stdout: @covergroup_without_items.expected
*/
module top;
  bit clk;
  int calls;
  function int count();
    calls++;
    return calls;
  endfunction
  covergroup none @(posedge clk);
  endgroup
  covergroup weightless with function sample (int value);
    option.weight = 0;
    type_option.weight = 0;
  endgroup
  covergroup some;
    point: coverpoint clk;
  endgroup
  none n = new;
  weightless w = new;
  some s = new;
  int covered, total;
  initial begin
    clk = 1;
    s.sample();
    n.sample();
    w.sample(count());
    covered = 5;
    total = 5;
    $display("%0.1f", n.get_inst_coverage(covered, total));
    $display("%0d %0d %0.1f", covered, total, none::get_coverage());
    $display("%0.1f %0.1f %0d", w.get_inst_coverage(), weightless::get_coverage(), calls);
    $display("%0.1f", $get_coverage());
  end
endmodule
