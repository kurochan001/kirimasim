// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
module top;
initial begin
  $error("same");
  $warning("same");
  $fatal(2, "same");
end final $info("same");
endmodule
