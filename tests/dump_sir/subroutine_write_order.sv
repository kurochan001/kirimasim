// What a process writes through the functions it calls (SIR_SPEC.md 3.4)
// and what an always_comb reads through them (SCHEDULER_SPEC.md 6.3), in
// the order they are found: a virtual call takes every override, a cycle of
// calls is followed to its end, a range that a wider one already held
// covers is left out, and a range equal to one already held is not
// repeated (P7 W4).
module top;
  logic [7:0] v, w, sel, out;
  int arr[4];
  int a, b, c;

  class base;
    virtual function void m();
      a = 1;
    endfunction
  endclass
  class one extends base;
    function void m();
      v[3:0] = 4'h1;
      b = 2;
    endfunction
  endclass
  class two extends base;
    function void m();
      arr[2] = 3;
      v = 8'h0;
      a = 4;
    endfunction
  endclass

  // Holds v before its callees offer v[3:0], which v covers, and v and a,
  // which equal ranges held by then.
  function automatic void every(base x);
    v = 8'hff;
    x.m();
  endfunction

  // A cycle: ping takes pong's w, wider than its own w[1:0], and pong
  // leaves out ping's w[1:0], which its w covers.
  function automatic void ping(int k);
    w[1:0] = 2'b01;
    if (k > 0) pong(k - 1);
  endfunction
  function automatic void pong(int k);
    w = 8'h0;
    c = k;
    if (k > 0) ping(k - 1);
  endfunction

  function automatic logic [7:0] low();
    return w & v;
  endfunction
  function automatic logic [7:0] pick(logic [7:0] s);
    return s ^ low();
  endfunction

  base h;
  initial begin
    one o;
    two t;
    o = new;
    t = new;
    h = o;
    every(h);
    h = t;
    every(h);
    ping(3);
    arr[1] = 0;
  end

  always_comb out = pick(sel);
endmodule
