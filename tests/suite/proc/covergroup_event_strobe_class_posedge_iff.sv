/*
:name: covergroup_event_strobe_class_posedge_iff
:description: a strobed covergroup in a class samples once in a time step
:tags: proc coverage
:type: simulation
:lrm: 1800-2023 19.3 19.7.1
:oracle: spec
:spec_check: ai
:fourstate: no
:nondeterministic: no
:generator: gen_covergroup_event_matrix.py@1
:top_module: top
:expected_stdout: @covergroup_event_strobe_class_posedge_iff.expected
*/
class box;
  bit clk, gate;
  event hit;
  int seen;
  function int note(int value);
    $write(" %0d", value);
    return value;
  endfunction
  covergroup watch @(posedge clk iff (gate));
    type_option.strobe = 1;
    point: coverpoint note(seen) { bins values[] = {[0:9]}; }
  endgroup
  function new;
    watch = new;
  endfunction
  task run;
    gate = 1;
    seen = 1; clk = 1; clk = 0; seen = 2; #0 clk = 1; clk = 0; seen = 3;
    #1 $write("\n");
    seen = 4; clk = 1; clk = 0; gate = 0; seen = 5;
    #1 $write("\n");
    seen = 6; clk = 1; clk = 0; gate = 1; seen = 7;
    #1 $write("\n");
    seen = 8; watch.sample(); seen = 9;
    #1 $write("\n");
  endtask
endclass
module top;
  box own = new;
  initial own.run();
endmodule
