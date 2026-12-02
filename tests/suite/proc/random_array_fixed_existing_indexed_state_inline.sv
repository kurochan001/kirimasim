/*
:name: random_array_fixed_existing_indexed_state_inline
:description: Random array fixed existing indexed state inline
:tags: proc class random
:type: simulation
:lrm: 1800-2023 18.4 18.5.7.1
:oracle: spec
:spec_check: ai
:fourstate: no
:nondeterministic: no
:generator: gen_random_array_matrix.py@1
:top_module: top
:expected_stdout: @random_array_fixed_existing_indexed_state_inline.expected
*/
class entry;
  int value;
endclass
class packet;
  rand bit [2:0] a [1:-1];
  entry refs[$];
  constraint c {
    foreach (a[i]) a[i] == refs[1-i].value;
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
    for (int k=0; k<3; k++) begin
      e = new;
      e.value = k+1;
      o.refs.push_back(e);
    end
    o.refs.push_back(null);
    ok = o.randomize() with { foreach (a[j]) a[j] < 8; };
    ok &= $size(o.a) == 3;
    foreach (o.a[i]) ok &= (o.a[i] == o.refs[1-i].value);
    $display("%0d", ok);
  end
endmodule
