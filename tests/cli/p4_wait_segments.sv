// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
// Bodies that wait and run some of the segments between their waits in
// generated code and the others on the VM (CODEGEN_SPEC, entries). Each
// segment appends a 4-bit tag to order when it runs, so the trace shows which
// segments ran and in what order, whatever tier ran them. Locals that carry
// X/Z cross each change of tier.
module top;
  timeunit 1ns;
  timeprecision 1ns;
  logic [7:0] src = 8'b10xz_1010;
  logic [7:0] q = 8'h00;
  logic [7:0] acc;
  logic [63:0] order;
  string text, note;
  logic [95:0] wide = '0;
  event ev;
  bit clk;
  int n;

  function automatic logic [7:0] twice(logic [7:0] v);
    return v + v;
  endfunction

  always #2 clk = ~clk;

  // Entry, loop and exit change tier in both directions: the plusarg read
  // keeps the entry on the VM, the loop is generated and the report keeps the
  // exit on the VM. held carries X/Z from the VM into generated code and back.
  initial begin : chain
    automatic logic [7:0] held;
    if (!$value$plusargs("n=%d", n)) n = 3;
    held = src;
    for (int i = 0; i < n; i++) begin
      #2;
      held = held ^ 8'(i);
      acc <= held;
      order = {order[59:0], 4'h1};
    end
    #1;
    acc <= ~held;
    $display("t=%0t chain held=%b", $time, held);
    order = {order[59:0], 4'h2};
  end

  // An always body whose delay is registered on the VM and continues in
  // generated code, whose edge wait is registered in generated code and
  // continues on the VM. The string temporary stays on the VM side.
  always begin : turns
    #3;
    q[3:0] <= q[3:0] + 4'd1;
    order = {order[59:0], 4'h3};
    @(posedge clk);
    text = $sformatf("q%0d", q[3:0]);
    q[7:4] <= q[3:0];
    order = {order[59:0], 4'h4};
  end

  // A named-event wait and its continuation stay on the VM; the delay after
  // it continues in generated code.
  initial begin : named
    @ev;
    order = {order[59:0], 4'h5};
    #1;
    order = {order[59:0], 4'h6};
  end

  initial begin : trigger
    #4 ->ev;
  end

  // A function call keeps only its own segment on the VM.
  initial begin : calls
    automatic logic [7:0] v = src;
    #4;
    v = twice(v);
    acc <= v;
    order = {order[59:0], 4'h7};
    #1;
    acc[0] <= v[0];
    order = {order[59:0], 4'h8};
  end

  // A loop without a wait keeps only the segment that holds it on the VM.
  initial begin : spin
    automatic int k = 0;
    #5;
    while (k < 4) k++;
    order = {order[59:0], 4'h9};
    #1;
    q[0] <= k[2];
    order = {order[59:0], 4'ha};
  end

  // Fork branches that wait after a VM segment and are cancelled by
  // disable fork: neither resumes.
  initial begin : parent
    fork
      begin
        $display("t=%0t branch a", $time);
        #5;
        order = {order[59:0], 4'hb};
      end
      begin
        #1;
        text = $sformatf("b%0d", 1);
        #5;
        order = {order[59:0], 4'hc};
      end
    join_none
    #3 disable fork;
    order = {order[59:0], 4'hd};
  end

  initial begin : observer
    #1;
    repeat (5) begin
      $display("t=%0t order=%h q=%b acc=%b text=%s", $time, order, q, acc, text);
      #2;
    end
    $finish;
  end

  // Wide temporaries in generated segments next to a string temporary in a
  // VM segment: only the generated blocks' temporaries need storage.
  initial begin : widen
    #2;
    wide = wide ^ 96'hffff_0000_ffff_0000_ffff_0000;
    #1;
    note = $sformatf("%h", wide[95:64]);
    #1;
    wide = wide ^ {32'h1, 64'h0};
  end
endmodule
