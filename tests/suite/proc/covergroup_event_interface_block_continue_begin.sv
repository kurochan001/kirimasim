/*
:name: covergroup_event_interface_block_continue_begin
:description: samples at the begin of a block (interface)
:tags: proc coverage
:type: simulation
:lrm: 1800-2023 19.3
:oracle: spec
:spec_check: ai
:fourstate: no
:nondeterministic: no
:generator: gen_covergroup_event_matrix.py@1
:top_module: top
:expected_stdout: @covergroup_event_interface_block_continue_begin.expected
*/
interface bus;
  int seen;
  function int note(int value);
    $write(" %0d", value);
    return value;
  endfunction
  task run(bit early);
    repeat (1) begin : job
      int start;
      start = seen;
      seen = 2;
      if (early) continue;
      seen = start + 2;
    end
  endtask
  covergroup watch @@(begin run.job);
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
