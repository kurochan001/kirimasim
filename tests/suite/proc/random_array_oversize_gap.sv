/*
:name: random_array_oversize_gap
:description: Random array oversize gap
:tags: proc class random
:type: simulation
:lrm: 1800-2023 18.4 18.5.7.1
:oracle: spec
:spec_check: ai
:fourstate: no
:nondeterministic: no
:generator: gen_random_array_matrix.py@1
:top_module: top
:expected_stdout: @random_array_oversize_gap.expected
:expected_exit: 2
:expected_stderr_regex: kirima-randomize-size
*/
class packet;
  rand bit a[];
  constraint c { a.size() inside {1, 2000000000}; }
endclass
module top;
  packet o = new;
  initial void'(o.randomize());
endmodule
