// Nets of user-defined nettypes (6.6.7; SIR_SPEC.md 3.6): the storage of each
// driver, the resolution, a delay, and a net without a function.
module top;
  typedef struct { int n; logic [3:0] v; } pair;
  function automatic pair sum(input pair d[]);
    sum = '{0, 0};
    foreach (d[i]) sum.n += d[i].n;
  endfunction
  nettype pair net_t with sum;
  nettype pair plain_t;
  pair a = '{1, 2}, b = '{3, 4};
  net_t #2 joined;
  net_t alone;
  plain_t plain;
  assign joined = a;
  assign joined = b;
  assign alone = a;
  assign plain = b;
endmodule
