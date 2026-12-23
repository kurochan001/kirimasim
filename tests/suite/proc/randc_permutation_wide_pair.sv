/*
:name: randc_permutation_wide_pair
:description: Cyclic randomization wide pair
:tags: proc class random
:type: simulation
:lrm: 1800-2023 18.4.2 18.6.3 8.12
:oracle: spec
:spec_check: ai
:fourstate: no
:nondeterministic: no
:generator: gen_randc_matrix.py@2
:top_module: top
:expected_stdout: @randc_permutation_wide_pair.expected
*/
class bag;
  randc bit [8:0] value; randc bit [8:0] y; rand bit [31:0] x; constraint k {x == value + y; value % 64 inside {3, 4}; y % 64 inside {3, 4}; x[0] == 0;}
endclass
module top;
  bag q = new;
  bit ok = 1;
  task automatic period(bag o, int draws);
    bit seen[int];
    repeat (draws) begin
      if (!o.randomize() || !(o.x == o.value + o.y && o.x[0] == 0 && o.y % 64 inside {3, 4}) || seen.exists(int'(o.value))) ok = 0;
      seen[int'(o.value)] = 1;
    end
    if (seen.num() != draws) ok = 0;
  endtask
  initial begin
    period(q, 16);
    period(q, 16);
    $display("%0d", ok);
  end
endmodule
