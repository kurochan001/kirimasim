/*
:name: tagged_union_sensitivity
:description: always_comb runs again when only the tag of what it reads changes, and @ and wait see a member
:tags: values
:type: simulation
:lrm: 1800-2023 9.2.2.2.1, 9.4.2, 9.4.3, 11.9
:oracle: spec
:spec_check: ai
:fourstate: no
:nondeterministic: no
:top_module: top
:expected_stdout: @tagged_union_sensitivity.expected
*/
module top;
  typedef union tagged { bit [7:0] A; bit [7:0] B; } item_t;
  item_t it, arr[2];
  string kind;
  bit [7:0] first;
  int runs, changes;
  always_comb begin
    case (it) matches
      tagged A .*: kind = "A";
      tagged B .*: kind = "B";
      default: kind = "none";
    endcase
    runs = runs + 1;
  end
  always_comb first = arr[1] matches tagged A .a ? a : 8'hff;
  initial begin
    #1 $display("%s %h", kind, first);
    it = tagged A 0;
    #1 $display("%s", kind);
    it = tagged B 0;
    #1 $display("%s", kind);
    arr[1] = tagged A 5;
    #1 $display("%h", first);
    arr[1].A = 6;
    #1 $display("%h", first);
    arr[1] = tagged B 6;
    #1 $display("%h", first);
    fork
      begin
        wait (it.B == 3);
        $display("waited at %0t", $time);
      end
      begin
        @(it.B);
        $display("changed at %0t", $time);
      end
      begin
        #2 it.B = 2;
        #2 it.B = 3;
      end
    join
    $display("%s %0d", kind, runs);
  end
endmodule
