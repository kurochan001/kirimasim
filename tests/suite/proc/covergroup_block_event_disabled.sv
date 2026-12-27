/*
:name: covergroup_block_event_disabled
:description: a block that another process disables takes no sample at its end
:tags: proc coverage
:type: simulation
:lrm: 1800-2023 19.3 9.6
:oracle: spec
:spec_check: ai
:fourstate: no
:nondeterministic: no
:top_module: top
:expected_stdout: @covergroup_block_event_disabled.expected
*/
module top;
  int seen;
  covergroup ends @@(end top.main.first or end top.main.second or begin top.main.first or
                    end top.main.loop.own);
    point: coverpoint seen {bins b[] = {[0 : 4]};}
  endgroup
  ends group = new;
  int covered, total, i;
  initial begin : main
    fork
      begin : first
        seen = 1;
        #5 seen = 2;
      end
      begin : second
        #1 seen = 3;
        #1 seen = 4;
      end
    join_none
    #3 disable first;
    #5;
    // The begin of `first`, at 0, and the end of `second`, at 4.
    void'(group.point.get_inst_coverage(covered, total));
    $display("%0d of %0d", covered, total);
    // A block that disables itself does not reach its end; it does so once.
    for (i = 0; i < 2; i++) begin : loop
      begin : own
        seen = 3 - i;
        if (i == 0) disable own;
      end
    end
    void'(group.point.get_inst_coverage(covered, total));
    $display("%0d of %0d", covered, total);
  end
endmodule
