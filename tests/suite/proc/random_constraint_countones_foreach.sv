/*
:name: random_constraint_countones_foreach
:description: Constraint countones foreach
:tags: proc class random
:type: simulation
:lrm: 1800-2023 18.5 18.7 20.9
:oracle: spec
:spec_check: ai
:fourstate: no
:nondeterministic: no
:generator: gen_constraint_function_matrix.py@1
:top_module: top
:expected_stdout: @random_constraint_countones_foreach.expected
*/
class packet;
  rand bit [3:0] value[2];
  constraint count { foreach (value[i]) $countones(value[i]) == i + 1; }
endclass
module top;
  packet p = new;
  initial begin
    bit ok;
    ok = p.randomize();
    $display("%0d", ok && $countones(p.value[0]) == 1 && $countones(p.value[1]) == 2);
  end
endmodule
