/*
:name: randc_permutation_disconnected_exact
:description: Cyclic randomization disconnected exact
:tags: proc class random
:type: simulation
:lrm: 1800-2023 18.4.2 18.6.3 8.12
:oracle: spec
:spec_check: ai
:fourstate: no
:nondeterministic: no
:generator: gen_randc_matrix.py@2
:top_module: top
:expected_stdout: @randc_permutation_disconnected_exact.expected
*/
module top;
  class bag;
    randc bit [1:0] x;
    rand bit [1:0] y, other;
    rand bit [2:0] spare;
    bit switched, limit_spare;
    constraint connected { !switched -> y == x; switched -> y == (x ^ 1); }
    constraint independent { limit_spare -> spare < 5; }
  endclass
  initial begin
    static bit ok = 1;
    for (int seed = 0; seed < 16; seed++) begin
      automatic bag original = new;
      automatic bag tested, reference;
      original.srandom(seed + 10);
      if (!original.randomize()) ok = 0;
      tested = new original;
      tested.limit_spare = 1; reference = new original;
      tested.srandom(seed);
      reference.srandom(seed);
      if (!tested.randomize() || !reference.randomize() || tested.x != reference.x) ok = 0;
    end
    $display("%0d", ok);
  end
endmodule
