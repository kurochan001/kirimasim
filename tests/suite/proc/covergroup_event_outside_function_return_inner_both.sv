/*
:name: covergroup_event_outside_function_return_inner_both
:description: samples at the begin and end of a function (outside)
:tags: proc coverage
:type: simulation
:lrm: 1800-2023 19.3
:oracle: spec
:spec_check: ai
:fourstate: no
:nondeterministic: no
:generator: gen_covergroup_event_matrix.py@1
:top_module: top
:expected_stdout: @covergroup_event_outside_function_return_inner_both.expected
*/
class box;
  static int seen;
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
endclass
module top;
  function int note(int value);
    $write(" %0d", value);
    return value;
  endfunction
  covergroup watch @@(begin box::job or end box::job);
    point: coverpoint note(box::seen) { bins values[] = {[0:3]}; }
  endgroup
  watch group = new;
  box one = new, two = new;
  initial begin
    box::seen = 1;
    $write("1");
    void'(one.job(1));
    #5 $write("\n0");
    box::seen = 1;
    void'(two.job(0));
    #5 $write("\n");
  end
endmodule
