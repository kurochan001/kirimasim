/*
:name: enclosed_struct_in_messages
:description: Containers of structures in other types: mailboxes, patterns, tagged unions and random sequences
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
:expected_stdout: @enclosed_struct_in_messages.expected
*/
package kinds;
  typedef struct { int n; string s; } item_t;
  typedef item_t list_t[$];
  typedef struct { int k; list_t c; } part_t;
  typedef list_t rows_t[2];
  function automatic item_t mk(int n); return '{n, $sformatf("s%0d", n)}; endfunction
endpackage
import kinds::*;
module top;
  typedef union tagged { void none; part_t some; } maybe_t;
  mailbox #(part_t) m = new;
  part_t p, q;
  rows_t r;
  maybe_t u;
  initial begin
    p.k = 2; p.c.push_back(mk(1));
    m.put(p); p.c.push_back(mk(2)); m.put(p); p.c.delete();
    m.peek(q); $display("%p", q);
    m.get(q); m.get(q); $display("%p %0d", q, m.num());
    if (q matches '{.k, .c}) begin c.push_back(mk(k)); $display("%0d %p", c.size(), c[2]); end
    if (q.c matches .c) $display("%s", c[1].s);
    $display("%0d", q.c.size());
    u = tagged some q;
    u.some.c.push_back(mk(3));
    case (u) matches
      tagged some '{.k, .c}: $display("some %0d %0d %s", k, c.size(), c[$].s);
      tagged none: $display("none");
    endcase
    u = tagged none;
    $display("%p", u);
    randsequence (main)
      main: one one;
      one: { automatic rows_t z; z[1].push_back(mk(6)); r[0] = {r[0], z[1]}; };
    endsequence
    $display("%p", r);
  end
endmodule
