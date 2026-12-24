/*
:name: tagged_union_stale_member
:description: always_comb that reads a member runs again when only the tag changes, and finds another member
:tags: values
:type: simulation
:lrm: 1800-2023 9.2.2.2.1, 11.9
:oracle: spec
:spec_check: ai
:fourstate: no
:nondeterministic: no
:top_module: top
:expected_stdout: @tagged_union_stale_member.expected
:expected_stderr: @tagged_union_stale_member.stderr
:expected_exit: 2
*/
module top;
  typedef union tagged { bit [7:0] A; bit [7:0] B; } item_t;
  item_t it = tagged A 0;
  bit [7:0] value;
  always_comb value = it.A + 1;
  initial begin
    #1 $display("%0d", value);
    // The leaf of A keeps its value, 0.
    it = tagged B 5;
    #1 $display("not reached");
  end
endmodule
