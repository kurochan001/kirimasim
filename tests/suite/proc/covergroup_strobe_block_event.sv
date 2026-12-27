/*
:name: covergroup_strobe_block_event
:description: strobe delays neither block events nor sample()
:tags: proc coverage
:type: simulation
:lrm: 1800-2023 19.3 19.7.1
:oracle: spec
:spec_check: ai
:fourstate: no
:nondeterministic: no
:top_module: top
:expected_stdout: @covergroup_strobe_block_event.expected
*/
module top;
  int seen;
  function int note(int value);
    $write(" %0d", value);
    return value;
  endfunction
  covergroup watch @@(end job);
    type_option.strobe = 1;
    point: coverpoint note(seen) {bins b[] = {[0 : 7]};}
  endgroup
  watch group = new;
  task job(int value);
    seen = value;
  endtask
  initial begin
    job(1);
    job(2);
    seen = 3;
    group.sample();
    seen = 4;
    #1 $display(" %0d", watch::type_option.strobe);
  end
endmodule
