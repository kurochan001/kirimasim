/*
:name: random_array_queue_existing_neighbors_base
:description: Random array queue existing neighbors base
:tags: proc class random
:type: simulation
:lrm: 1800-2023 18.4 18.5.7.1
:oracle: spec
:spec_check: ai
:fourstate: no
:nondeterministic: no
:generator: gen_random_array_matrix.py@1
:top_module: top
:expected_stdout: @random_array_queue_existing_neighbors_base.expected
*/
class entry;
  int value;
endclass
class packet;
  rand bit [2:0] a [$];
  entry refs[$];
  constraint c {
    foreach (a[i]) if (i != 0) a[i] != a[i-1];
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
    ok = base.randomize();
    ok &= o.a.size() == 3;
    foreach (o.a[i]) ok &= (i == 0 || o.a[i] != o.a[i-1]);
    $display("%0d", ok);
  end
endmodule
