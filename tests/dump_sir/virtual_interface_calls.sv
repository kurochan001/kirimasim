// What a process writes through functions that it calls by their names and
// that use a virtual interface (SIR_SPEC.md 3.4): a function that writes the
// member, one that calls a function of the interface, and one that calls
// either of them. The member of every instance is in `writes` and in
// `through`.
interface bus;
  int u, v, w;
  function void set(int n);
    v = n;
  endfunction
endinterface

module top;
  bus b1(), b2();
  virtual bus x = b1;
  int a;

  function void own(int n);
    x.u = n;
  endfunction
  function void relay(int n);
    x.set(n);
  endfunction
  function void both(int n);
    own(n);
    relay(n);
  endfunction

  always_comb own(a);
  initial relay(1);
  initial both(2);

  // By its name too: b1.v is written for certain.
  initial begin
    b1.v = 3;
    relay(4);
  end
endmodule
