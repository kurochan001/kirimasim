/*
:name: covergroup_event_class_function_return_inner_both
:description: samples at the begin and end of a function (class)
:tags: proc coverage
:type: simulation
:lrm: 1800-2023 19.3
:oracle: spec
:spec_check: ai
:fourstate: no
:nondeterministic: no
:generator: gen_covergroup_event_matrix.py@1
:top_module: top
:expected_stdout: @covergroup_event_class_function_return_inner_both.expected
*/
class box;
  int seen;
  function int note(int value);
    $write(" %0d", value);
    return value;
  endfunction
  covergroup watch @@(begin job or end job);
    point: coverpoint note(seen) { bins values[] = {[0:3]}; }
  endgroup
  function int job(bit early);
    int start;
    start = seen;
    seen = 2;
    if (early) begin : inner
      for (int i = 0; i < 2; i++) return i;
    end
    seen = start + 2;
    return 1;
  endfunction
  function new;
    watch = new;
  endfunction
endclass
module top;
  box own = new, other = new;
  initial begin
    own.seen = 1;
    $write("1");
    void'(own.job(1));
    #5 $write("\n0");
    own.seen = 1;
    void'(own.job(0));
    #5 $write("\n");
  end
endmodule
