// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
module p5_field_hooks;
  import uvm_pkg::*;
  class owner_reg extends uvm_reg;
    function new();
      super.new("owner", 8, UVM_NO_COVERAGE);
    endfunction
  endclass
  initial begin
    owner_reg owner;
    uvm_reg_field field_h;
    owner = new;
    field_h = new("field_h");
    field_h.configure(owner, 8, 0, "RW", 0, 'h12, 1, 1, 0);
    field_h.reset();
    field_h.set('h35);
    field_h.value.rand_mode(0);
    field_h.value = 'hfe;
    if (field_h.get() != 'h35 || field_h.get_mirrored_value() != 'h12)
      $fatal(1, "field setup");
    if (!field_h.randomize() with {value == 'h35;})
      $fatal(1, "pre_randomize did not restore the disabled field");
    if (field_h.value != 'h35 || field_h.get() != 'h35)
      $fatal(1, "disabled field after successful check");
    field_h.value.rand_mode(1);
    if (!field_h.randomize() with {value == 'h91;})
      $fatal(1, "active field could not be randomized");
    if (field_h.value != 'h91 || field_h.get() != 'h91 ||
        field_h.get_mirrored_value() != 'h12)
      $fatal(1, "post_randomize desired or mirror mismatch");
    $display("UT: UVM register field pre_randomize and post_randomize passed");
    $finish;
  end
endmodule
