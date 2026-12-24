// An inout port whose net inside has a driver is joined to the net outside
// (23.3.3.7). In a design that calls $sdf_annotate it waits as a load point
// until all ports are known. When the port of a later instance has made the
// net outside a uwire (Table 23-1), the join is not supported. That has to be
// said, as without the join nothing carries the value out of the port (#367).
module drives_whole(inout wire p);
  assign p = 1'b1;
endmodule
module drives_vector(inout tri [1:0] p);
  assign p = 2'b10;
endmodule
module reads #(parameter W = 1) (input uwire [W-1:0] p);
endmodule
module top;
  wire n;
  tri [1:0] v;
  drives_whole a(n);
  drives_vector b(v);
  reads #(1) c(n);
  reads #(2) d(v);
  initial $sdf_annotate("late_uwire_inout.sdf");
endmodule
