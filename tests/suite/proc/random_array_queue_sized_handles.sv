/*
:name: random_array_queue_sized_handles
:description: Random array queue sized handles
:tags: proc class random
:type: simulation
:lrm: 1800-2023 18.4 18.5.7.1
:oracle: spec
:spec_check: ai
:fourstate: no
:nondeterministic: no
:generator: gen_random_array_matrix.py@1
:top_module: top
:expected_stdout: @random_array_queue_sized_handles.expected
*/
class entry;
  rand bit [2:0] v;
  bit before_hook, after_hook;
  constraint c { v == 5; }
  function void pre_randomize(); before_hook = 1; endfunction
  function void post_randomize(); after_hook = 1; endfunction
endclass
class packet;
  rand entry a [$];
  constraint c { a.size() == 4; }
endclass
module top;
  packet o = new;
  entry e = new;
  initial begin
    bit ok;
    o.a.push_back(e); o.a.push_back(null);
    ok = o.randomize();
    ok &= o.a[0] == e && o.a[3] == null;
    ok &= e.v == 5 && e.before_hook && e.after_hook;
    $display("%0d", ok);
  end
endmodule
