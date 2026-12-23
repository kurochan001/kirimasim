/*
:name: randc_permutation_wide_copied
:description: Cyclic randomization wide copied
:tags: proc class random
:type: simulation
:lrm: 1800-2023 18.4.2 18.6.3 8.12
:oracle: spec
:spec_check: ai
:fourstate: no
:nondeterministic: no
:generator: gen_randc_matrix.py@2
:top_module: top
:expected_stdout: @randc_permutation_wide_copied.expected
*/
class bag;
  randc bit [8:0] value;
endclass
module top;
  bag q = new;
  bit ok = 1;
  task automatic period(bag o, int draws);
    bit seen[int];
    repeat (draws) begin
      if (!o.randomize() || !(1'b1) || seen.exists(int'(o.value))) ok = 0;
      seen[int'(o.value)] = 1;
    end
    if (seen.num() != draws) ok = 0;
  endtask
  initial begin
    period(q, 0);
    begin
      static bag copy;
      static int half[$], rest[$], other[$];
      repeat (300) begin ok &= 1'(q.randomize()); half.push_back(int'(q.value)); end
      copy = new q;
      repeat (212) begin ok &= 1'(q.randomize()); rest.push_back(int'(q.value)); end
      repeat (212) begin ok &= 1'(copy.randomize()); other.push_back(int'(copy.value)); end
      rest.sort(); other.sort();
      if (rest != other) ok = 0;
      rest = {rest, half};
      rest = rest.unique();
      if (rest.size() != 512) ok = 0;
    end
    $display("%0d", ok);
  end
endmodule
