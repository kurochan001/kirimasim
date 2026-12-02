/*
:name: random_array_queue_sized_range_inline
:description: Random array queue sized range inline
:tags: proc class random
:type: simulation
:lrm: 1800-2023 18.4 18.5.7.1
:oracle: spec
:spec_check: ai
:fourstate: no
:nondeterministic: no
:generator: gen_random_array_matrix.py@1
:top_module: top
:expected_stdout: @random_array_queue_sized_range_inline.expected
*/
class entry;
  int value;
endclass
class packet;
  rand bit [2:0] a [$];
  entry refs[$];
  constraint c {
    a.size() == 4;
    foreach (a[i]) a[i] inside {[2:5]};
  }
  function int draw(); return randomize(); endfunction
endclass
class child extends packet;
endclass
module top;
  child o = new;
  packet base;
  initial begin
    bit ok;
    entry e;
    base = o;
    repeat (3) o.a.push_back(0);
    ok = o.randomize() with { foreach (a[j]) a[j] < 8; };
    ok &= o.a.size() == 4;
    foreach (o.a[i]) ok &= (o.a[i] inside {[2:5]});
    $display("%0d", ok);
  end
endmodule
