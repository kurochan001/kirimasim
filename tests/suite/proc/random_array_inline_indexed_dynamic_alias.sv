/*
:name: random_array_inline_indexed_dynamic_alias
:description: Random array inline indexed dynamic alias
:tags: proc class random
:type: simulation
:lrm: 1800-2023 18.4 18.5.7.1 18.7
:oracle: spec
:spec_check: ai
:fourstate: no
:nondeterministic: no
:generator: gen_random_array_matrix.py@1
:top_module: top
:expected_stdout: @random_array_inline_indexed_dynamic_alias.expected
*/
class packet;
  packet refs[];
  rand bit [2:0] x;
  rand bit [2:0] selected[2];
endclass
module top;
  packet o = new;
  packet first_ref;
  packet other = new;
  initial begin
    bit ok;
    first_ref = o;
    o.x = 0;
    other.x = 6;
    o.refs = new[3];
    o.refs[0] = first_ref;
    o.refs[1] = other;
    ok = o.randomize() with {
      selected[0] == 3;
      selected[1] == 6;
      foreach (refs[i]) {
        if (i == 0) selected[0] == refs[i].x;
        if (i == 1) selected[1] == refs[i].x;
      }
    };
    ok &= o.x == 3;
    $display("%0d", ok && other.x == 6);
  end
endmodule
