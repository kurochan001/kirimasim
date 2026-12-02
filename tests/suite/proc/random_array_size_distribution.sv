/*
:name: random_array_size_distribution
:description: Random array size distribution
:tags: proc class random
:type: simulation
:lrm: 1800-2023 18.4 18.5.7.1
:oracle: spec
:spec_check: ai
:fourstate: no
:nondeterministic: no
:generator: gen_random_array_matrix.py@1
:top_module: top
:expected_stdout: @random_array_size_distribution.expected
*/
class packet;
  rand bit a[];
  rand bit witness;
  constraint c {
    a.size() inside {[1:10]};
    witness -> a.size() == 1;
    foreach (a[i]) a[i] == 1;
  }
endclass
module top;
  packet o = new;
  initial begin
    int counts[11];
    bit ok;
    ok = 1;
    repeat (3000) begin
      ok &= o.randomize();
      counts[o.a.size()]++;
      foreach (o.a[i]) ok &= o.a[i];
    end
    for (int i=1; i<=10; i++) ok &= counts[i] inside {[202:398]};
    $display("%0d", ok);
  end
endmodule
