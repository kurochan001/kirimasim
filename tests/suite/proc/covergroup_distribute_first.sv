/*
:name: covergroup_distribute_first
:description: distribute_first shares the values out before the with clause drops some
:tags: proc coverage
:type: simulation
:lrm: 1800-2023 19.5.1.1 19.7.1
:oracle: spec
:spec_check: ai
:fourstate: no
:nondeterministic: no
:top_module: top
:expected_stdout: @covergroup_distribute_first.expected
*/
module top;
  logic [3:0] x;
  covergroup later;
    point: coverpoint x {bins b[4] = {[0 : 9]} with (item != 1);}
  endgroup
  covergroup ahead;
    type_option.distribute_first = 1;
    point: coverpoint x {bins b[4] = {[0 : 9]} with (item != 1);}
  endgroup
  // Two of the five bins keep no value and do not count.
  covergroup emptied;
    type_option.distribute_first = 1;
    point: coverpoint x {
      bins b[5] = {[0 : 9]} with (item < 5);
      bins each[] = {[10 : 15]} with (item > 13);
      bins one = {[10 : 15]} with (item == 11);
    }
  endgroup
  later a = new;
  ahead b = new;
  emptied e = new;
  int ca, ta, cb, tb, ce, te;
  initial begin
    $display("%0d %0d", later::type_option.distribute_first, ahead::type_option.distribute_first);
    // later: the nine values left make the bins {0 2} {3 4} {5 6} {7 8 9}.
    // ahead: the ten values make {0 1} {2 3} {4 5} {6 7 8 9}, without the 1.
    for (int i = 0; i < 16; i += 3) begin
      x = i;
      a.sample();
      b.sample();
      e.sample();
      void'(a.point.get_inst_coverage(ca, ta));
      void'(b.point.get_inst_coverage(cb, tb));
      void'(e.point.get_inst_coverage(ce, te));
      $display("%0d: %0d/%0d %0d/%0d %0d/%0d", i, ca, ta, cb, tb, ce, te);
    end
  end
endmodule
