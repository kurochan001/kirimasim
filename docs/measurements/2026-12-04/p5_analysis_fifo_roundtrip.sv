// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
module p5_analysis_fifo_roundtrip;
  import uvm_pkg::*;
  initial begin
    automatic uvm_tlm_analysis_fifo#(int) fifo = new("measured_fifo");
    int transactions, value;
    if (!$value$plusargs("transactions=%d", transactions)) $fatal(1);
    for (int i = 0; i < transactions; ++i) begin
      fifo.write(i);
      if (!fifo.try_get(value) || value != i) $fatal(1);
    end
    if (!fifo.is_empty()) $fatal(1);
    $display("UT: verified %0d", transactions);
    $finish;
  end
endmodule
