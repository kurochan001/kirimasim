/*
:name: enclosed_struct_rows_nested
:description: a queue of queues of structures in an array of two dimensions, in nine places
:tags: 7.6
:type: simulation
:lrm: 7.2 7.4 7.5 7.6 7.8 7.10 13.5
:issue: 299
:oracle: spec
:spec_check: ai
:fourstate: yes
:nondeterministic: no
:generator: gen_enclosed_struct_container_matrix.py@1
:top_module: top
:expected_stdout: @enclosed_struct_rows_nested.expected
*/
package types;
  typedef struct { int n; string s = "-"; logic [3:0] b = 9; int d[2]; } item_t;
  typedef item_t list_t[$][$];
  typedef list_t all_t[1:0][3:2];
  function automatic item_t mk(int n);
    mk.n = n; mk.s = $sformatf("s%0d", n); mk.b = 4'(n); mk.d = '{n, -n};
  endfunction
  function automatic string text(list_t v);
    string list = $sformatf("%0d:", v.size());
    foreach (v[i, k]) list = {list, $sformatf(" %0d.%0d=%0d/%s/%h/%0d", i, k, v[i][k].n, v[i][k].s, v[i][k].b, v[i][k].d[1])};
    return list;
  endfunction
  function automatic void show(string what, all_t v);
    $display("%s %s | %s", what, text(v[1][2]), text(v[0][3]));
  endfunction
  function automatic int sum(const ref list_t v);
    foreach (v[i, k]) sum += v[i][k].n;
  endfunction
  function automatic int total(const ref all_t v); return sum(v[1][2]) + sum(v[0][3]); endfunction
  function automatic void least(ref list_t v); v[0][0].b = 3; endfunction
  function automatic void change(ref all_t v); least(v[1][2]); least(v[0][3]); endfunction
  function automatic void grow(ref list_t v); v.push_back('{mk(20)}); endfunction
  function automatic void bump(ref item_t v); v.n += 100; endfunction
  task automatic swap(inout all_t v, inout all_t w);
    automatic all_t t = v; #1; v = w; w = t;
  endtask
  function automatic all_t made(int count);
    if (count == 1) begin made[1][2].push_back('{mk(30), mk(40)}); made[0][3].push_back('{mk(31), mk(41)}); end
    else begin made[1][2].push_back('{mk(30), mk(40)}); made[1][2].push_back('{mk(31), mk(41)}); made[0][3].push_back('{mk(31), mk(41)}); made[0][3].push_back('{mk(32), mk(42)}); end
  endfunction
  task automatic give(output all_t v); v = made(1); endtask
endpackage
package store; types::all_t m; endpackage
module child; types::all_t m; endmodule
interface bus; types::all_t m; endinterface
package classes;
  import types::*;
  class holder;
    all_t m;
    static all_t s;
    task run(int one);
      automatic all_t w;
      show("method empty", m);
      m[1][2].push_back('{mk(1), mk(11)}); m[1][2].push_back('{mk(2), mk(12)});
      m[0][3].push_back('{mk(4), mk(14)}); m[0][3].push_back('{mk(5), mk(15)}); m[0][3].push_back('{mk(6), mk(16)});
      show("method filled", m);
      w = m;
      m[1][2][1][1].n = 40; m[1][2][1][1].b[2:1] = 0; m[1 - one][3][2][1].s = {m[1 - one][3][2][1].s, "!"}; m[1 - one][3][2][1].d[one] += 7; m[1 - one][3][2][1].n++;
      m[0][3][0][1] = m[1][2][1][1];
      show("method written", m);
      show("method copy", w);
      $display("method equal %0d %0d %0d %0d", m == w, m != w, m[1][2] == m[1][2], m[0][3] === w[0][3]);
      $display("method whole %p", m);
      m[one][one + 1] = w[1 - one][3];
      show("method part", m);
      m[0][3] = '{'{mk(7)}, '{mk(8), mk(9)}};
      $display("method pattern %0d %0d", m[0][3].size(), total(m));
      change(m);
      show("method ref", m);
      grow(m[1][2]);
      bump(m[one][one + 1][1][1]);
      show("method references", m);
      swap(m, w);
      show("method inout", m);
      show("method inout w", w);
      give(m);
      show("method output", m);
      m = one == 1 ? made(2) : m;
      show("method result", m);
      m[0][3].delete();
      show("method deleted", m);
    endtask
  endclass
endpackage
module top;
  import types::*;
  import classes::*;
  all_t m;
  int one = 1;
  child part();
  bus b();
  virtual bus v = b;
  holder o = new, p = new;
  task automatic in_module();
    automatic all_t w;
    show("module empty", m);
    m[1][2].push_back('{mk(1), mk(11)}); m[1][2].push_back('{mk(2), mk(12)});
    m[0][3].push_back('{mk(4), mk(14)}); m[0][3].push_back('{mk(5), mk(15)}); m[0][3].push_back('{mk(6), mk(16)});
    show("module filled", m);
    w = m;
    m[1][2][1][1].n = 40; m[1][2][1][1].b[2:1] = 0; m[1 - one][3][2][1].s = {m[1 - one][3][2][1].s, "!"}; m[1 - one][3][2][1].d[one] += 7; m[1 - one][3][2][1].n++;
    m[0][3][0][1] = m[1][2][1][1];
    show("module written", m);
    show("module copy", w);
    $display("module equal %0d %0d %0d %0d", m == w, m != w, m[1][2] == m[1][2], m[0][3] === w[0][3]);
    $display("module whole %p", m);
    m[one][one + 1] = w[1 - one][3];
    show("module part", m);
    m[0][3] = '{'{mk(7)}, '{mk(8), mk(9)}};
    $display("module pattern %0d %0d", m[0][3].size(), total(m));
    change(m);
    show("module ref", m);
    grow(m[1][2]);
    bump(m[one][one + 1][1][1]);
    show("module references", m);
    swap(m, w);
    show("module inout", m);
    show("module inout w", w);
    give(m);
    show("module output", m);
    m = one == 1 ? made(2) : m;
    show("module result", m);
    m[0][3].delete();
    show("module deleted", m);
  endtask
  task automatic in_package();
    automatic all_t w;
    show("package empty", store::m);
    store::m[1][2].push_back('{mk(1), mk(11)}); store::m[1][2].push_back('{mk(2), mk(12)});
    store::m[0][3].push_back('{mk(4), mk(14)}); store::m[0][3].push_back('{mk(5), mk(15)}); store::m[0][3].push_back('{mk(6), mk(16)});
    show("package filled", store::m);
    w = store::m;
    store::m[1][2][1][1].n = 40; store::m[1][2][1][1].b[2:1] = 0; store::m[1 - one][3][2][1].s = {store::m[1 - one][3][2][1].s, "!"}; store::m[1 - one][3][2][1].d[one] += 7; store::m[1 - one][3][2][1].n++;
    store::m[0][3][0][1] = store::m[1][2][1][1];
    show("package written", store::m);
    show("package copy", w);
    $display("package equal %0d %0d %0d %0d", store::m == w, store::m != w, store::m[1][2] == store::m[1][2], store::m[0][3] === w[0][3]);
    $display("package whole %p", store::m);
    store::m[one][one + 1] = w[1 - one][3];
    show("package part", store::m);
    store::m[0][3] = '{'{mk(7)}, '{mk(8), mk(9)}};
    $display("package pattern %0d %0d", store::m[0][3].size(), total(store::m));
    change(store::m);
    show("package ref", store::m);
    grow(store::m[1][2]);
    bump(store::m[one][one + 1][1][1]);
    show("package references", store::m);
    swap(store::m, w);
    show("package inout", store::m);
    show("package inout w", w);
    give(store::m);
    show("package output", store::m);
    store::m = one == 1 ? made(2) : store::m;
    show("package result", store::m);
    store::m[0][3].delete();
    show("package deleted", store::m);
  endtask
  task automatic in_instance();
    automatic all_t w;
    show("instance empty", part.m);
    part.m[1][2].push_back('{mk(1), mk(11)}); part.m[1][2].push_back('{mk(2), mk(12)});
    part.m[0][3].push_back('{mk(4), mk(14)}); part.m[0][3].push_back('{mk(5), mk(15)}); part.m[0][3].push_back('{mk(6), mk(16)});
    show("instance filled", part.m);
    w = part.m;
    part.m[1][2][1][1].n = 40; part.m[1][2][1][1].b[2:1] = 0; part.m[1 - one][3][2][1].s = {part.m[1 - one][3][2][1].s, "!"}; part.m[1 - one][3][2][1].d[one] += 7; part.m[1 - one][3][2][1].n++;
    part.m[0][3][0][1] = part.m[1][2][1][1];
    show("instance written", part.m);
    show("instance copy", w);
    $display("instance equal %0d %0d %0d %0d", part.m == w, part.m != w, part.m[1][2] == part.m[1][2], part.m[0][3] === w[0][3]);
    $display("instance whole %p", part.m);
    part.m[one][one + 1] = w[1 - one][3];
    show("instance part", part.m);
    part.m[0][3] = '{'{mk(7)}, '{mk(8), mk(9)}};
    $display("instance pattern %0d %0d", part.m[0][3].size(), total(part.m));
    change(part.m);
    show("instance ref", part.m);
    grow(part.m[1][2]);
    bump(part.m[one][one + 1][1][1]);
    show("instance references", part.m);
    swap(part.m, w);
    show("instance inout", part.m);
    show("instance inout w", w);
    give(part.m);
    show("instance output", part.m);
    part.m = one == 1 ? made(2) : part.m;
    show("instance result", part.m);
    part.m[0][3].delete();
    show("instance deleted", part.m);
  endtask
  task automatic in_interface();
    automatic all_t w;
    show("interface empty", v.m);
    v.m[1][2].push_back('{mk(1), mk(11)}); v.m[1][2].push_back('{mk(2), mk(12)});
    v.m[0][3].push_back('{mk(4), mk(14)}); v.m[0][3].push_back('{mk(5), mk(15)}); v.m[0][3].push_back('{mk(6), mk(16)});
    show("interface filled", v.m);
    w = v.m;
    v.m[1][2][1][1].n = 40; v.m[1][2][1][1].b[2:1] = 0; v.m[1 - one][3][2][1].s = {v.m[1 - one][3][2][1].s, "!"}; v.m[1 - one][3][2][1].d[one] += 7; v.m[1 - one][3][2][1].n++;
    v.m[0][3][0][1] = v.m[1][2][1][1];
    show("interface written", v.m);
    show("interface copy", w);
    $display("interface equal %0d %0d %0d %0d", v.m == w, v.m != w, v.m[1][2] == v.m[1][2], v.m[0][3] === w[0][3]);
    $display("interface whole %p", v.m);
    v.m[one][one + 1] = w[1 - one][3];
    show("interface part", v.m);
    v.m[0][3] = '{'{mk(7)}, '{mk(8), mk(9)}};
    $display("interface pattern %0d %0d", v.m[0][3].size(), total(v.m));
    change(v.m);
    show("interface ref", v.m);
    grow(v.m[1][2]);
    bump(v.m[one][one + 1][1][1]);
    show("interface references", v.m);
    swap(v.m, w);
    show("interface inout", v.m);
    show("interface inout w", w);
    give(v.m);
    show("interface output", v.m);
    v.m = one == 1 ? made(2) : v.m;
    show("interface result", v.m);
    v.m[0][3].delete();
    show("interface deleted", v.m);
  endtask
  task automatic in_automatic();
    automatic all_t w;
    automatic all_t y;
    show("automatic empty", y);
    y[1][2].push_back('{mk(1), mk(11)}); y[1][2].push_back('{mk(2), mk(12)});
    y[0][3].push_back('{mk(4), mk(14)}); y[0][3].push_back('{mk(5), mk(15)}); y[0][3].push_back('{mk(6), mk(16)});
    show("automatic filled", y);
    w = y;
    y[1][2][1][1].n = 40; y[1][2][1][1].b[2:1] = 0; y[1 - one][3][2][1].s = {y[1 - one][3][2][1].s, "!"}; y[1 - one][3][2][1].d[one] += 7; y[1 - one][3][2][1].n++;
    y[0][3][0][1] = y[1][2][1][1];
    show("automatic written", y);
    show("automatic copy", w);
    $display("automatic equal %0d %0d %0d %0d", y == w, y != w, y[1][2] == y[1][2], y[0][3] === w[0][3]);
    $display("automatic whole %p", y);
    y[one][one + 1] = w[1 - one][3];
    show("automatic part", y);
    y[0][3] = '{'{mk(7)}, '{mk(8), mk(9)}};
    $display("automatic pattern %0d %0d", y[0][3].size(), total(y));
    change(y);
    show("automatic ref", y);
    grow(y[1][2]);
    bump(y[one][one + 1][1][1]);
    show("automatic references", y);
    swap(y, w);
    show("automatic inout", y);
    show("automatic inout w", w);
    give(y);
    show("automatic output", y);
    y = one == 1 ? made(2) : y;
    show("automatic result", y);
    y[0][3].delete();
    show("automatic deleted", y);
  endtask
  task automatic in_static();
    automatic all_t w;
    static all_t y;
    show("static empty", y);
    y[1][2].push_back('{mk(1), mk(11)}); y[1][2].push_back('{mk(2), mk(12)});
    y[0][3].push_back('{mk(4), mk(14)}); y[0][3].push_back('{mk(5), mk(15)}); y[0][3].push_back('{mk(6), mk(16)});
    show("static filled", y);
    w = y;
    y[1][2][1][1].n = 40; y[1][2][1][1].b[2:1] = 0; y[1 - one][3][2][1].s = {y[1 - one][3][2][1].s, "!"}; y[1 - one][3][2][1].d[one] += 7; y[1 - one][3][2][1].n++;
    y[0][3][0][1] = y[1][2][1][1];
    show("static written", y);
    show("static copy", w);
    $display("static equal %0d %0d %0d %0d", y == w, y != w, y[1][2] == y[1][2], y[0][3] === w[0][3]);
    $display("static whole %p", y);
    y[one][one + 1] = w[1 - one][3];
    show("static part", y);
    y[0][3] = '{'{mk(7)}, '{mk(8), mk(9)}};
    $display("static pattern %0d %0d", y[0][3].size(), total(y));
    change(y);
    show("static ref", y);
    grow(y[1][2]);
    bump(y[one][one + 1][1][1]);
    show("static references", y);
    swap(y, w);
    show("static inout", y);
    show("static inout w", w);
    give(y);
    show("static output", y);
    y = one == 1 ? made(2) : y;
    show("static result", y);
    y[0][3].delete();
    show("static deleted", y);
  endtask
  task automatic in_property();
    automatic all_t w;
    show("property empty", o.m);
    o.m[1][2].push_back('{mk(1), mk(11)}); o.m[1][2].push_back('{mk(2), mk(12)});
    o.m[0][3].push_back('{mk(4), mk(14)}); o.m[0][3].push_back('{mk(5), mk(15)}); o.m[0][3].push_back('{mk(6), mk(16)});
    show("property filled", o.m);
    w = o.m;
    o.m[1][2][1][1].n = 40; o.m[1][2][1][1].b[2:1] = 0; o.m[1 - one][3][2][1].s = {o.m[1 - one][3][2][1].s, "!"}; o.m[1 - one][3][2][1].d[one] += 7; o.m[1 - one][3][2][1].n++;
    o.m[0][3][0][1] = o.m[1][2][1][1];
    show("property written", o.m);
    show("property copy", w);
    $display("property equal %0d %0d %0d %0d", o.m == w, o.m != w, o.m[1][2] == o.m[1][2], o.m[0][3] === w[0][3]);
    $display("property whole %p", o.m);
    o.m[one][one + 1] = w[1 - one][3];
    show("property part", o.m);
    o.m[0][3] = '{'{mk(7)}, '{mk(8), mk(9)}};
    $display("property pattern %0d %0d", o.m[0][3].size(), total(o.m));
    change(o.m);
    show("property ref", o.m);
    grow(o.m[1][2]);
    bump(o.m[one][one + 1][1][1]);
    show("property references", o.m);
    swap(o.m, w);
    show("property inout", o.m);
    show("property inout w", w);
    give(o.m);
    show("property output", o.m);
    o.m = one == 1 ? made(2) : o.m;
    show("property result", o.m);
    o.m[0][3].delete();
    show("property deleted", o.m);
  endtask
  task automatic in_static_property();
    automatic all_t w;
    show("static_property empty", holder::s);
    holder::s[1][2].push_back('{mk(1), mk(11)}); holder::s[1][2].push_back('{mk(2), mk(12)});
    holder::s[0][3].push_back('{mk(4), mk(14)}); holder::s[0][3].push_back('{mk(5), mk(15)}); holder::s[0][3].push_back('{mk(6), mk(16)});
    show("static_property filled", holder::s);
    w = holder::s;
    holder::s[1][2][1][1].n = 40; holder::s[1][2][1][1].b[2:1] = 0; holder::s[1 - one][3][2][1].s = {holder::s[1 - one][3][2][1].s, "!"}; holder::s[1 - one][3][2][1].d[one] += 7; holder::s[1 - one][3][2][1].n++;
    holder::s[0][3][0][1] = holder::s[1][2][1][1];
    show("static_property written", holder::s);
    show("static_property copy", w);
    $display("static_property equal %0d %0d %0d %0d", holder::s == w, holder::s != w, holder::s[1][2] == holder::s[1][2], holder::s[0][3] === w[0][3]);
    $display("static_property whole %p", holder::s);
    holder::s[one][one + 1] = w[1 - one][3];
    show("static_property part", holder::s);
    holder::s[0][3] = '{'{mk(7)}, '{mk(8), mk(9)}};
    $display("static_property pattern %0d %0d", holder::s[0][3].size(), total(holder::s));
    change(holder::s);
    show("static_property ref", holder::s);
    grow(holder::s[1][2]);
    bump(holder::s[one][one + 1][1][1]);
    show("static_property references", holder::s);
    swap(holder::s, w);
    show("static_property inout", holder::s);
    show("static_property inout w", w);
    give(holder::s);
    show("static_property output", holder::s);
    holder::s = one == 1 ? made(2) : holder::s;
    show("static_property result", holder::s);
    holder::s[0][3].delete();
    show("static_property deleted", holder::s);
  endtask
  initial begin
    in_module();
    in_package();
    in_instance();
    in_interface();
    in_automatic();
    in_static();
    in_property();
    in_static_property();
    p.run(1);
  end
endmodule
