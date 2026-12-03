// Original measurement companion for the UVM stage 4 inline-constraint case.
module p5_uvm_item_solves;
  import uvm_pkg::*;
  class measured_item extends uvm_sequence_item;
    rand int code;
    int completed;
    function new();
      super.new("item");
    endfunction
    function void post_randomize();
      completed++;
    endfunction
  endclass
  initial begin
    int iterations;
    measured_item item = new;
    if (!$value$plusargs("solves=%d", iterations)) iterations = 1;
    repeat (iterations) begin
      if (!item.randomize() with { code == 55; }) $fatal(1, "solve failed");
      if (item.code != 55) $fatal(1, "wrong constrained value");
    end
    if (item.completed != iterations) $fatal(1, "missing post_randomize");
    $display("UT: verified %0d solves", item.completed);
    $finish;
  end
endmodule
