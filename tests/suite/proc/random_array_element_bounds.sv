/*
:name: random_array_element_bounds
:description: Random array element bounds
:tags: proc class random
:type: simulation
:lrm: 1800-2023 18.4 18.5.7.1
:oracle: spec
:spec_check: ai
:fourstate: no
:nondeterministic: no
:generator: gen_random_array_matrix.py@1
:top_module: top
:expected_stdout: @random_array_element_bounds.expected
:expected_exit: 2
:expected_stderr_regex: outside its array
*/
class packet;
  rand bit a[];
  constraint c { a.size() == 2; foreach (a[i]) a[i] == a[i-1]; }
endclass
module top;
  packet o = new;
  initial void'(o.randomize());
endmodule
