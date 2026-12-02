/*
:name: random_array_queue_sized_indexed_state_inline
:description: Random array queue sized indexed state inline
:tags: proc class random
:type: simulation
:lrm: 1800-2023 18.4 18.5.7.1
:oracle: spec
:spec_check: ai
:fourstate: no
:nondeterministic: no
:generator: gen_random_array_matrix.py@1
:top_module: top
:expected_stdout: @random_array_queue_sized_indexed_state_inline.expected
*/
class entry;
  int value;
endclass
class packet;
  rand bit [2:0] a [$];
  entry refs[$];
  constraint c {
    a.size() == 4;
    foreach (a[i]) a[i] == refs[i].value;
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
    for (int k=0; k<4; k++) begin
      e = new;
      e.value = k+1;
      o.refs.push_back(e);
    end
    o.refs.push_back(null);
    ok = o.randomize() with { foreach (a[j]) a[j] < 8; };
    ok &= o.a.size() == 4;
    foreach (o.a[i]) ok &= (o.a[i] == o.refs[i].value);
    $display("%0d", ok);
  end
endmodule
