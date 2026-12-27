/*
:name: covergroup_block_event_nested
:description: leaving several named blocks at once ends each of them, inner first
:tags: proc coverage
:type: simulation
:lrm: 1800-2023 19.3
:oracle: spec
:spec_check: ai
:fourstate: no
:nondeterministic: no
:top_module: top
:expected_stdout: @covergroup_block_event_nested.expected
*/
module top;
  int seen;
  function int note(int value);
    $write(" %0d", value);
    return value;
  endfunction
  covergroup inner_end @@(end run.outer.inner);
    point: coverpoint note(seen) {bins b[] = {[0 : 9]};}
  endgroup
  covergroup outer_end @@(end run.outer);
    point: coverpoint note(seen + 10) {bins b[] = {[10 : 19]};}
  endgroup
  covergroup run_end @@(end run);
    point: coverpoint note(seen + 20) {bins b[] = {[20 : 29]};}
  endgroup
  inner_end a = new;
  outer_end b = new;
  run_end c = new;
  task run(int how);
    begin : outer
      seen = 1;
      begin : inner
        seen = 2;
        if (how == 1) return;
        if (how == 2) disable inner;
        if (how == 3) disable outer;
        if (how == 4) disable run;
        seen = 3;
      end
      seen = 4;
    end
    seen = 5;
  endtask
  initial
    for (int how = 0; how < 5; how++) begin
      $write("%0d:", how);
      run(how);
      $write("\n");
    end
endmodule
