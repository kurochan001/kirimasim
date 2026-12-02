/*
:name: random_array_second_phase_rollback
:description: Random array second phase rollback
:tags: proc class random
:type: simulation
:lrm: 1800-2023 18.4 18.5.7.1
:oracle: spec
:spec_check: ai
:fourstate: no
:nondeterministic: no
:generator: gen_random_array_matrix.py@1
:top_module: top
:expected_stdout: @random_array_second_phase_rollback.expected
*/
class packet;
  rand bit [1:0] a[];
  rand bit mark;
  constraint c { a.size() == 4; foreach (a[i]) a[i] > 3; mark == 0; }
endclass
module top;
  packet o = new;
  initial begin
    int result;
    o.mark = 1;
    o.a = new[2];
    o.a[0] = 3;
    o.a[1] = 2;
    result = o.randomize();
    $display("%0d", result == 0 && o.mark && o.a.size() == 2 && o.a[0] == 3 && o.a[1] == 2);
  end
endmodule
