/*
:name: covergroup_event_interface_fork_join_any_disable_both
:description: samples at the begin and end of a fork join any (interface)
:tags: proc coverage
:type: simulation
:lrm: 1800-2023 19.3
:oracle: spec
:spec_check: ai
:fourstate: no
:nondeterministic: no
:generator: gen_covergroup_event_matrix.py@1
:top_module: top
:expected_stdout: @covergroup_event_interface_fork_join_any_disable_both.expected
*/
interface bus;
  int seen;
  function int note(int value);
    $write(" %0d", value);
    return value;
  endfunction
  task run(bit early);
    fork : job
      begin
        #1 seen = 2;
        if (early) disable job;
        seen = 3;
      end
      #4;
    join_any
  endtask
  covergroup watch @@(begin run.job or end run.job);
    point: coverpoint note(seen) { bins values[] = {[0:3]}; }
  endgroup
  watch group = new;
  initial begin
    seen = 1;
    $write("1");
    run(1);
    #5 $write("\n0");
    seen = 1;
    run(0);
    #5 $write("\n");
  end
endinterface
module top;
  bus b();
endmodule
