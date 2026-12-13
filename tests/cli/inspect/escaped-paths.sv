// Copyright (c) 2026 The kirimasim Authors
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

module leaf(input logic [3:0] data);
endmodule

module parent(input logic [3:0] data);
  leaf dot(.data(data));
endmodule

module escaped_top;
  logic [3:0] \signal."word ;
  parent branch(.data(\signal."word ));
  leaf \branch.dot (.data(\signal."word ));
  leaf bank[2:1](.data(\signal."word ));
  leaf \bank[1] (.data(\signal."word ));
  leaf \quoted"x (.data(\signal."word ));
  for (genvar i = 3; i < 5; i++) begin : \block.one
    leaf \child[2] (.data(\signal."word ));
  end
endmodule
