/*
:name: random_constraint_countones_state_xz
:description: Constraint countones state xz
:tags: proc class random
:type: simulation
:lrm: 1800-2023 18.5 18.7 20.9
:oracle: spec
:spec_check: ai
:fourstate: yes
:nondeterministic: no
:generator: gen_constraint_function_matrix.py@1
:top_module: top
:expected_stdout: @random_constraint_countones_state_xz.expected
*/
class packet;
  rand bit selected;
  logic [3:0] state = 4'b1xz1;
  constraint count { selected == ($countones(state) == 2); }
endclass
module top;
  packet p = new;
  initial begin
    bit ok;
    ok = p.randomize();
    $display("%0d", ok && p.selected);
  end
endmodule
