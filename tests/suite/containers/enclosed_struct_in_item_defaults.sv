/*
:name: enclosed_struct_in_item_defaults
:description: Containers of structures in other types: the defaults of what such a container holds, in elements that it makes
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
:expected_stdout: @enclosed_struct_in_item_defaults.expected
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
  typedef struct { int n = 7; string s = "z"; } own_t;
  typedef struct { own_t c[]; own_t m[int]; } part_t;
  part_t a[2], b[$];
  initial begin
    a[1].c = new[2];
    a[1].m[3].n = 1;
    $display("%p", a);
    b.push_back(a[1]);
    b[0].c = new[3](a[1].c);
    b[0].c[2].s = "y";
    $display("%p", b);
    $display("%0d %s", b[0].m[3].n, b[0].m[3].s);
  end
endmodule
