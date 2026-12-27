/*
:name: enclosed_struct_in_constant_table
:description: Containers of structures in other types: the default of a constant's associative array (7.9.11), which a copy does not take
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
:expected_stdout: @enclosed_struct_in_constant_table.expected
*/
package kinds;
  typedef struct { int n; string s; } item_t;
  typedef item_t list_t[$];
  typedef struct { int k; list_t c; } part_t;
  typedef list_t rows_t[2];
  function automatic item_t mk(int n); return '{n, $sformatf("s%0d", n)}; endfunction
endpackage
import kinds::*;
typedef item_t table_t[string];
typedef struct { int n; table_t m; } tab_t;
module sub #(tab_t P = '{3, '{"a": '{1, "x"}, default: '{9, "d"}}}) ();
  tab_t v = P;
  table_t w;
  initial begin
    $display("%0d %s %0d %s", P.m["a"].n, P.m["a"].s, P.m["zz"].n, P.m["zz"].s);
    w = P.m; w["b"] = P.m["other"];
    $display("%0d %0d %0d %s", v.m.num(), v.m["a"].n, w.num(), w["b"].s);
  end
endmodule
module top; sub s(); endmodule
