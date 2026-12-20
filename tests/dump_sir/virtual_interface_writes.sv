// What a process writes through a virtual interface (SIR_SPEC.md 3.4): the
// member of every instance is in `writes`, and in `through` when only a
// handle leads to it. A range that the process also writes by a name, or
// drives, is not in `through`.
interface bus;
  int u, v, w;
  function void set(int n);
    v = n;
  endfunction
endinterface

module top;
  bus b1(), b2();
  virtual bus x = b1, y = b2;
  int a, b, c;

  // Through the handle only: the member, then the function's write.
  always_comb x.w = a;
  initial y.set(1);

  // By the name of b1, and through the handle.
  initial begin
    b1.v = 2;
    y.v = 3;
  end

  // The function's write through the handle, and what the assignment drives.
  function automatic int low(int n);
    y.u = n;
    y.w = n;
    return n;
  endfunction
  assign b1.u = low(b);
endmodule
