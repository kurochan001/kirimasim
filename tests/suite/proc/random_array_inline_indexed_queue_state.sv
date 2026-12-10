/*
:name: random_array_inline_indexed_queue_state
:description: Random array inline indexed queue state
:tags: proc class random
:type: simulation
:lrm: 1800-2023 18.4 18.5.7.1 18.7
:oracle: spec
:spec_check: ai
:fourstate: no
:nondeterministic: no
:generator: gen_random_array_matrix.py@1
:top_module: top
:expected_stdout: @random_array_inline_indexed_queue_state.expected
*/
class entry;
  bit [2:0] x;
endclass
class packet;
  entry refs[$];
  rand bit [2:0] x;
  rand bit [2:0] selected[2];
endclass
module top;
  packet o = new;
  entry first_ref;
  entry other = new;
  initial begin
    bit ok;
    first_ref = new;
    first_ref.x = 3;
    other.x = 6;
    o.refs.push_back(first_ref);
    o.refs.push_back(other);
    o.refs.push_back(null);
    ok = o.randomize() with {
      selected[0] == 3;
      selected[1] == 6;
      foreach (refs[i]) {
        if (i == 0) selected[0] == refs[i].x;
        if (i == 1) selected[1] == refs[i].x;
      }
    };
    $display("%0d", ok && other.x == 6);
  end
endmodule
