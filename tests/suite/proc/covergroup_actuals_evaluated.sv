/*
:name: covergroup_actuals_evaluated
:description: a construction of a covergroup evaluates each actual once, whatever its type and whether or not the covergroup reads it
:tags: proc coverage class
:type: simulation
:lrm: 1800-2023 19.3 13.5.1
:issue: 441
:oracle: spec
:spec_check: ai
:fourstate: no
:nondeterministic: no
:top_module: top
:expected_stdout: @covergroup_actuals_evaluated.expected
*/
interface port;
  logic [3:0] v;
endinterface

module top;
  typedef enum {A, B} kind;
  typedef struct { int n; string s; } pair;
  typedef int list[$];
  typedef int row[2];
  typedef int table_t[string];
  class item;
    int n;
  endclass
  class value #(type T = int);
    static int calls;
    static function T of(T x);
      ++calls;
      return x;
    endfunction
    static function int take();
      take = calls;
      calls = 0;
    endfunction
  endclass

  bit [3:0] x = 3;
  port bus();
  item object = new;
  list queue = '{1, 2};
  row fixed = '{1, 2};
  table_t table_ = '{"a": 1};
  pair both = '{1, "b"};
  virtual port ifc = bus;

  // Nothing reads the arguments.
  covergroup integers(int a, bit [99:0] b, kind c, real d); coverpoint x; endgroup
  covergroup others(string a, item b, virtual port c, pair d); coverpoint x; endgroup
  covergroup arrays(int a[$], int b[2], int c[string], int d[]); coverpoint x; endgroup
  // Bins and a guard read some of them.
  covergroup reads(int a[$], int b[2], int n, string s);
    coverpoint x iff (n > 0) { bins v[n] = {[0:7]}; bins w = {n}; }
  endgroup
  integers i;
  others o;
  arrays r;
  reads d;

  // The class of the object decides which covergroup is made.
  class base;
    covergroup cg(int n, string s, int a[$]); p: coverpoint x { bins v = {[0:3]}; } endgroup
    function new();
      cg = new(value#(int)::of(2), value#(string)::of("s"), value#(list)::of(queue));
    endfunction
  endclass
  class derived extends base;
    covergroup extends cg; p: coverpoint x { bins v = {[4:7]}; } endgroup
  endclass
  base h;
  derived e;

  initial begin
    i = new(value#(int)::of(1), value#(bit [99:0])::of(2), value#(kind)::of(B), value#(real)::of(0.5));
    $display("integers %0d %0d %0d %0d", value#(int)::take(), value#(bit [99:0])::take(), value#(kind)::take(),
             value#(real)::take());
    o = new(value#(string)::of("s"), value#(item)::of(object), value#(virtual port)::of(ifc), value#(pair)::of(both));
    $display("others %0d %0d %0d %0d", value#(string)::take(), value#(item)::take(), value#(virtual port)::take(),
             value#(pair)::take());
    r = new(value#(list)::of(queue), value#(row)::of(fixed), value#(table_t)::of(table_), value#(list)::of(queue));
    $display("arrays %0d %0d %0d", value#(list)::take(), value#(row)::take(), value#(table_t)::take());
    r = new('{value#(int)::of(1), value#(int)::of(2)}, '{value#(int)::of(3), value#(int)::of(3)}, '{"a": value#(int)::of(4)},
            {queue, value#(int)::of(5)});
    $display("elements %0d", value#(int)::take());
    d = new(value#(list)::of(queue), value#(row)::of(fixed), value#(int)::of(2), value#(string)::of("s"));
    d.sample();
    $display("reads %0d %0d %0d %0d, %0.2f", value#(list)::take(), value#(row)::take(), value#(int)::take(),
             value#(string)::take(), d.get_inst_coverage());
    h = new;
    $display("base %0d %0d %0d", value#(int)::take(), value#(string)::take(), value#(list)::take());
    e = new;
    $display("derived %0d %0d %0d", value#(int)::take(), value#(string)::take(), value#(list)::take());
  end
endmodule
