/*
:name: covergroup_block_event_copy
:description: the calls of a shallow copy are no block events of the original
:tags: proc coverage
:type: simulation
:lrm: 1800-2023 8.12 19.3 19.4
:oracle: spec
:spec_check: ai
:fourstate: no
:nondeterministic: no
:top_module: top
:expected_stdout: @covergroup_block_event_copy.expected
*/
module top;
  class item;
    int v;
    covergroup own @@(begin run or end run);
      point: coverpoint v {bins b[] = {[0 : 7]};}
    endgroup
    function new;
      own = new;
    endfunction
    function void run(int value);
      v = value;
    endfunction
  endclass
  item a, b;
  initial begin
    a = new;
    a.run(1);
    b = new a;
    // A sample of `a` during the call of `b` would count its value of now.
    a.v = 5;
    b.run(2);
    $display("%b %0.1f", b.own == null, a.own.get_inst_coverage());
    a.run(3);
    $display("%0.1f", a.own.get_inst_coverage());
  end
endmodule
