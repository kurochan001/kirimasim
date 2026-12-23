/*
:name: randc_permutation_wide_subset
:description: Cyclic randomization wide subset
:tags: proc class random
:type: simulation
:lrm: 1800-2023 18.4.2 18.6.3 8.12
:oracle: spec
:spec_check: ai
:fourstate: no
:nondeterministic: no
:generator: gen_randc_matrix.py@2
:top_module: top
:expected_stdout: @randc_permutation_wide_subset.expected
*/
class bag;
  randc bit [15:0] value; int n = 40; constraint k {value inside {[1:n]};}
endclass
module top;
  bag q = new;
  bit ok = 1;
  task automatic period(bag o, int draws);
    bit seen[int];
    repeat (draws) begin
      if (!o.randomize() || !(o.value inside {[1:40]}) || seen.exists(int'(o.value))) ok = 0;
      seen[int'(o.value)] = 1;
    end
    if (seen.num() != draws) ok = 0;
  endtask
  initial begin
    period(q, 40);
    period(q, 40);
    $display("%0d", ok);
  end
endmodule
