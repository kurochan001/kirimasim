/*
:name: random_array_inline_state_handles
:description: Random array inline state handles
:tags: proc class random
:type: simulation
:lrm: 1800-2023 18.4 18.5.7.1
:oracle: spec
:spec_check: ai
:fourstate: no
:nondeterministic: no
:generator: gen_random_array_matrix.py@1
:top_module: top
:expected_stdout: @random_array_inline_state_handles.expected
*/
class entry;
  bit [2:0] x;
endclass
class packet;
  entry refs[$];
  rand bit [2:0] a[2];
endclass
module top;
  packet o = new;
  entry e = new;
  initial begin
    bit ok;
    e.x = 3;
    o.refs.push_back(e);
    e = new;
    e.x = 6;
    o.refs.push_back(e);
    o.refs.push_back(null);
    ok = o.randomize() with { foreach (refs[i]) if (i < 2) a[i] == refs[i].x; };
    $display("%0d", ok && o.a[0] == 3 && o.a[1] == 6);
  end
endmodule
