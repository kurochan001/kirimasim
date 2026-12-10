/*
:name: random_constraint_countones_variable_call
:description: Constraint countones variable call
:tags: proc class random
:type: simulation
:lrm: 1800-2023 18.5 18.7 20.9
:oracle: spec
:spec_check: ai
:fourstate: no
:nondeterministic: no
:generator: gen_constraint_function_matrix.py@1
:top_module: top
:expected_stdout: @random_constraint_countones_variable_call.expected
*/
module top;
  bit [7:0] value;
  initial begin
    bit ok;
    ok = std::randomize(value) with { $countones(value) == 3; value[0] == 1; };
    $display("%0d", ok && $countones(value) == 3);
  end
endmodule
