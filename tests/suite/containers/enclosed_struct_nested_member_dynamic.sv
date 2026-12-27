/*
:name: enclosed_struct_nested_member_dynamic
:description: a dynamic array of structures in a structure in a structure, in nine places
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
:expected_stdout: @enclosed_struct_nested_member_dynamic.expected
*/
package types;
  typedef struct { int n; string s = "-"; logic [3:0] b = 9; int d[2]; } item_t;
  typedef item_t list_t[];
  typedef struct { struct { list_t a; int k; } s; list_t b; int n; } all_t;
  function automatic item_t mk(int n);
    mk.n = n; mk.s = $sformatf("s%0d", n); mk.b = 4'(n); mk.d = '{n, -n};
  endfunction
  function automatic string text(list_t v);
    string list = $sformatf("%0d:", v.size());
    foreach (v[i]) list = {list, $sformatf(" %0d=%0d/%s/%h/%0d", i, v[i].n, v[i].s, v[i].b, v[i].d[1])};
    return list;
  endfunction
  function automatic void show(string what, all_t v);
    $display("%s %s | %s", what, text(v.s.a), text(v.b));
  endfunction
  function automatic int sum(const ref list_t v);
    foreach (v[i]) sum += v[i].n;
  endfunction
  function automatic int total(const ref all_t v); return sum(v.s.a) + sum(v.b); endfunction
  function automatic void least(ref list_t v); v[0].b = 3; endfunction
  function automatic void change(ref all_t v); least(v.s.a); least(v.b); endfunction
  function automatic void grow(ref list_t v); v = new[v.size() + 1](v); v[v.size() - 1] = mk(20); endfunction
  function automatic void bump(ref item_t v); v.n += 100; endfunction
  task automatic swap(inout all_t v, inout all_t w);
    automatic all_t t = v; #1; v = w; w = t;
  endtask
  function automatic all_t made(int count);
    if (count == 1) begin made.s.a = new[1]; made.s.a[0] = mk(30); made.b = new[1]; made.b[0] = mk(31); end
    else begin made.s.a = new[2]; made.s.a[0] = mk(30); made.s.a[1] = mk(31); made.b = new[2]; made.b[0] = mk(31); made.b[1] = mk(32); end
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
      m.s.a = new[2]; m.s.a[0] = mk(1); m.s.a[1] = mk(2);
      m.b = new[3]; m.b[0] = mk(4); m.b[1] = mk(5); m.b[2] = mk(6);
      m.n = 5;
      m.s.k = 6;
      show("method filled", m);
      w = m;
      m.s.a[1].n = 40; m.s.a[1].b[2:1] = 0; m.b[2].s = {m.b[2].s, "!"}; m.b[2].d[one] += 7; m.b[2].n++;
      m.b[0] = m.s.a[1];
      show("method written", m);
      show("method copy", w);
      $display("method equal %0d %0d %0d %0d", m == w, m != w, m.s.a == m.s.a, m.b === w.b);
      $display("method whole %p", m);
      m.s.a = w.b;
      show("method part", m);
      m.b = '{mk(7), mk(8)};
      $display("method pattern %0d %0d", m.b.size(), total(m));
      change(m);
      show("method ref", m);
      grow(m.s.a);
      bump(m.s.a[1]);
      show("method references", m);
      swap(m, w);
      show("method inout", m);
      show("method inout w", w);
      give(m);
      show("method output", m);
      m = one == 1 ? made(2) : m;
      show("method result", m);
      $display("method sum %0d", m.s.a.sum with (item.n));
      begin automatic item_t some[$] = m.s.a.find with (item.n > 30); $display("method find %0d %s", some.size(), some[0].s); end
      m.b.delete();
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
    m.s.a = new[2]; m.s.a[0] = mk(1); m.s.a[1] = mk(2);
    m.b = new[3]; m.b[0] = mk(4); m.b[1] = mk(5); m.b[2] = mk(6);
    m.n = 5;
    m.s.k = 6;
    show("module filled", m);
    w = m;
    m.s.a[1].n = 40; m.s.a[1].b[2:1] = 0; m.b[2].s = {m.b[2].s, "!"}; m.b[2].d[one] += 7; m.b[2].n++;
    m.b[0] = m.s.a[1];
    show("module written", m);
    show("module copy", w);
    $display("module equal %0d %0d %0d %0d", m == w, m != w, m.s.a == m.s.a, m.b === w.b);
    $display("module whole %p", m);
    m.s.a = w.b;
    show("module part", m);
    m.b = '{mk(7), mk(8)};
    $display("module pattern %0d %0d", m.b.size(), total(m));
    change(m);
    show("module ref", m);
    grow(m.s.a);
    bump(m.s.a[1]);
    show("module references", m);
    swap(m, w);
    show("module inout", m);
    show("module inout w", w);
    give(m);
    show("module output", m);
    m = one == 1 ? made(2) : m;
    show("module result", m);
    $display("module sum %0d", m.s.a.sum with (item.n));
    begin automatic item_t some[$] = m.s.a.find with (item.n > 30); $display("module find %0d %s", some.size(), some[0].s); end
    m.b.delete();
    show("module deleted", m);
  endtask
  task automatic in_package();
    automatic all_t w;
    show("package empty", store::m);
    store::m.s.a = new[2]; store::m.s.a[0] = mk(1); store::m.s.a[1] = mk(2);
    store::m.b = new[3]; store::m.b[0] = mk(4); store::m.b[1] = mk(5); store::m.b[2] = mk(6);
    store::m.n = 5;
    store::m.s.k = 6;
    show("package filled", store::m);
    w = store::m;
    store::m.s.a[1].n = 40; store::m.s.a[1].b[2:1] = 0; store::m.b[2].s = {store::m.b[2].s, "!"}; store::m.b[2].d[one] += 7; store::m.b[2].n++;
    store::m.b[0] = store::m.s.a[1];
    show("package written", store::m);
    show("package copy", w);
    $display("package equal %0d %0d %0d %0d", store::m == w, store::m != w, store::m.s.a == store::m.s.a, store::m.b === w.b);
    $display("package whole %p", store::m);
    store::m.s.a = w.b;
    show("package part", store::m);
    store::m.b = '{mk(7), mk(8)};
    $display("package pattern %0d %0d", store::m.b.size(), total(store::m));
    change(store::m);
    show("package ref", store::m);
    grow(store::m.s.a);
    bump(store::m.s.a[1]);
    show("package references", store::m);
    swap(store::m, w);
    show("package inout", store::m);
    show("package inout w", w);
    give(store::m);
    show("package output", store::m);
    store::m = one == 1 ? made(2) : store::m;
    show("package result", store::m);
    $display("package sum %0d", store::m.s.a.sum with (item.n));
    begin automatic item_t some[$] = store::m.s.a.find with (item.n > 30); $display("package find %0d %s", some.size(), some[0].s); end
    store::m.b.delete();
    show("package deleted", store::m);
  endtask
  task automatic in_instance();
    automatic all_t w;
    show("instance empty", part.m);
    part.m.s.a = new[2]; part.m.s.a[0] = mk(1); part.m.s.a[1] = mk(2);
    part.m.b = new[3]; part.m.b[0] = mk(4); part.m.b[1] = mk(5); part.m.b[2] = mk(6);
    part.m.n = 5;
    part.m.s.k = 6;
    show("instance filled", part.m);
    w = part.m;
    part.m.s.a[1].n = 40; part.m.s.a[1].b[2:1] = 0; part.m.b[2].s = {part.m.b[2].s, "!"}; part.m.b[2].d[one] += 7; part.m.b[2].n++;
    part.m.b[0] = part.m.s.a[1];
    show("instance written", part.m);
    show("instance copy", w);
    $display("instance equal %0d %0d %0d %0d", part.m == w, part.m != w, part.m.s.a == part.m.s.a, part.m.b === w.b);
    $display("instance whole %p", part.m);
    part.m.s.a = w.b;
    show("instance part", part.m);
    part.m.b = '{mk(7), mk(8)};
    $display("instance pattern %0d %0d", part.m.b.size(), total(part.m));
    change(part.m);
    show("instance ref", part.m);
    grow(part.m.s.a);
    bump(part.m.s.a[1]);
    show("instance references", part.m);
    swap(part.m, w);
    show("instance inout", part.m);
    show("instance inout w", w);
    give(part.m);
    show("instance output", part.m);
    part.m = one == 1 ? made(2) : part.m;
    show("instance result", part.m);
    $display("instance sum %0d", part.m.s.a.sum with (item.n));
    begin automatic item_t some[$] = part.m.s.a.find with (item.n > 30); $display("instance find %0d %s", some.size(), some[0].s); end
    part.m.b.delete();
    show("instance deleted", part.m);
  endtask
  task automatic in_interface();
    automatic all_t w;
    show("interface empty", v.m);
    v.m.s.a = new[2]; v.m.s.a[0] = mk(1); v.m.s.a[1] = mk(2);
    v.m.b = new[3]; v.m.b[0] = mk(4); v.m.b[1] = mk(5); v.m.b[2] = mk(6);
    v.m.n = 5;
    v.m.s.k = 6;
    show("interface filled", v.m);
    w = v.m;
    v.m.s.a[1].n = 40; v.m.s.a[1].b[2:1] = 0; v.m.b[2].s = {v.m.b[2].s, "!"}; v.m.b[2].d[one] += 7; v.m.b[2].n++;
    v.m.b[0] = v.m.s.a[1];
    show("interface written", v.m);
    show("interface copy", w);
    $display("interface equal %0d %0d %0d %0d", v.m == w, v.m != w, v.m.s.a == v.m.s.a, v.m.b === w.b);
    $display("interface whole %p", v.m);
    v.m.s.a = w.b;
    show("interface part", v.m);
    v.m.b = '{mk(7), mk(8)};
    $display("interface pattern %0d %0d", v.m.b.size(), total(v.m));
    change(v.m);
    show("interface ref", v.m);
    grow(v.m.s.a);
    bump(v.m.s.a[1]);
    show("interface references", v.m);
    swap(v.m, w);
    show("interface inout", v.m);
    show("interface inout w", w);
    give(v.m);
    show("interface output", v.m);
    v.m = one == 1 ? made(2) : v.m;
    show("interface result", v.m);
    $display("interface sum %0d", v.m.s.a.sum with (item.n));
    begin automatic item_t some[$] = v.m.s.a.find with (item.n > 30); $display("interface find %0d %s", some.size(), some[0].s); end
    v.m.b.delete();
    show("interface deleted", v.m);
  endtask
  task automatic in_automatic();
    automatic all_t w;
    automatic all_t y;
    show("automatic empty", y);
    y.s.a = new[2]; y.s.a[0] = mk(1); y.s.a[1] = mk(2);
    y.b = new[3]; y.b[0] = mk(4); y.b[1] = mk(5); y.b[2] = mk(6);
    y.n = 5;
    y.s.k = 6;
    show("automatic filled", y);
    w = y;
    y.s.a[1].n = 40; y.s.a[1].b[2:1] = 0; y.b[2].s = {y.b[2].s, "!"}; y.b[2].d[one] += 7; y.b[2].n++;
    y.b[0] = y.s.a[1];
    show("automatic written", y);
    show("automatic copy", w);
    $display("automatic equal %0d %0d %0d %0d", y == w, y != w, y.s.a == y.s.a, y.b === w.b);
    $display("automatic whole %p", y);
    y.s.a = w.b;
    show("automatic part", y);
    y.b = '{mk(7), mk(8)};
    $display("automatic pattern %0d %0d", y.b.size(), total(y));
    change(y);
    show("automatic ref", y);
    grow(y.s.a);
    bump(y.s.a[1]);
    show("automatic references", y);
    swap(y, w);
    show("automatic inout", y);
    show("automatic inout w", w);
    give(y);
    show("automatic output", y);
    y = one == 1 ? made(2) : y;
    show("automatic result", y);
    $display("automatic sum %0d", y.s.a.sum with (item.n));
    begin automatic item_t some[$] = y.s.a.find with (item.n > 30); $display("automatic find %0d %s", some.size(), some[0].s); end
    y.b.delete();
    show("automatic deleted", y);
  endtask
  task automatic in_static();
    automatic all_t w;
    static all_t y;
    show("static empty", y);
    y.s.a = new[2]; y.s.a[0] = mk(1); y.s.a[1] = mk(2);
    y.b = new[3]; y.b[0] = mk(4); y.b[1] = mk(5); y.b[2] = mk(6);
    y.n = 5;
    y.s.k = 6;
    show("static filled", y);
    w = y;
    y.s.a[1].n = 40; y.s.a[1].b[2:1] = 0; y.b[2].s = {y.b[2].s, "!"}; y.b[2].d[one] += 7; y.b[2].n++;
    y.b[0] = y.s.a[1];
    show("static written", y);
    show("static copy", w);
    $display("static equal %0d %0d %0d %0d", y == w, y != w, y.s.a == y.s.a, y.b === w.b);
    $display("static whole %p", y);
    y.s.a = w.b;
    show("static part", y);
    y.b = '{mk(7), mk(8)};
    $display("static pattern %0d %0d", y.b.size(), total(y));
    change(y);
    show("static ref", y);
    grow(y.s.a);
    bump(y.s.a[1]);
    show("static references", y);
    swap(y, w);
    show("static inout", y);
    show("static inout w", w);
    give(y);
    show("static output", y);
    y = one == 1 ? made(2) : y;
    show("static result", y);
    $display("static sum %0d", y.s.a.sum with (item.n));
    begin automatic item_t some[$] = y.s.a.find with (item.n > 30); $display("static find %0d %s", some.size(), some[0].s); end
    y.b.delete();
    show("static deleted", y);
  endtask
  task automatic in_property();
    automatic all_t w;
    show("property empty", o.m);
    o.m.s.a = new[2]; o.m.s.a[0] = mk(1); o.m.s.a[1] = mk(2);
    o.m.b = new[3]; o.m.b[0] = mk(4); o.m.b[1] = mk(5); o.m.b[2] = mk(6);
    o.m.n = 5;
    o.m.s.k = 6;
    show("property filled", o.m);
    w = o.m;
    o.m.s.a[1].n = 40; o.m.s.a[1].b[2:1] = 0; o.m.b[2].s = {o.m.b[2].s, "!"}; o.m.b[2].d[one] += 7; o.m.b[2].n++;
    o.m.b[0] = o.m.s.a[1];
    show("property written", o.m);
    show("property copy", w);
    $display("property equal %0d %0d %0d %0d", o.m == w, o.m != w, o.m.s.a == o.m.s.a, o.m.b === w.b);
    $display("property whole %p", o.m);
    o.m.s.a = w.b;
    show("property part", o.m);
    o.m.b = '{mk(7), mk(8)};
    $display("property pattern %0d %0d", o.m.b.size(), total(o.m));
    change(o.m);
    show("property ref", o.m);
    grow(o.m.s.a);
    bump(o.m.s.a[1]);
    show("property references", o.m);
    swap(o.m, w);
    show("property inout", o.m);
    show("property inout w", w);
    give(o.m);
    show("property output", o.m);
    o.m = one == 1 ? made(2) : o.m;
    show("property result", o.m);
    $display("property sum %0d", o.m.s.a.sum with (item.n));
    begin automatic item_t some[$] = o.m.s.a.find with (item.n > 30); $display("property find %0d %s", some.size(), some[0].s); end
    o.m.b.delete();
    show("property deleted", o.m);
  endtask
  task automatic in_static_property();
    automatic all_t w;
    show("static_property empty", holder::s);
    holder::s.s.a = new[2]; holder::s.s.a[0] = mk(1); holder::s.s.a[1] = mk(2);
    holder::s.b = new[3]; holder::s.b[0] = mk(4); holder::s.b[1] = mk(5); holder::s.b[2] = mk(6);
    holder::s.n = 5;
    holder::s.s.k = 6;
    show("static_property filled", holder::s);
    w = holder::s;
    holder::s.s.a[1].n = 40; holder::s.s.a[1].b[2:1] = 0; holder::s.b[2].s = {holder::s.b[2].s, "!"}; holder::s.b[2].d[one] += 7; holder::s.b[2].n++;
    holder::s.b[0] = holder::s.s.a[1];
    show("static_property written", holder::s);
    show("static_property copy", w);
    $display("static_property equal %0d %0d %0d %0d", holder::s == w, holder::s != w, holder::s.s.a == holder::s.s.a, holder::s.b === w.b);
    $display("static_property whole %p", holder::s);
    holder::s.s.a = w.b;
    show("static_property part", holder::s);
    holder::s.b = '{mk(7), mk(8)};
    $display("static_property pattern %0d %0d", holder::s.b.size(), total(holder::s));
    change(holder::s);
    show("static_property ref", holder::s);
    grow(holder::s.s.a);
    bump(holder::s.s.a[1]);
    show("static_property references", holder::s);
    swap(holder::s, w);
    show("static_property inout", holder::s);
    show("static_property inout w", w);
    give(holder::s);
    show("static_property output", holder::s);
    holder::s = one == 1 ? made(2) : holder::s;
    show("static_property result", holder::s);
    $display("static_property sum %0d", holder::s.s.a.sum with (item.n));
    begin automatic item_t some[$] = holder::s.s.a.find with (item.n > 30); $display("static_property find %0d %s", some.size(), some[0].s); end
    holder::s.b.delete();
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
