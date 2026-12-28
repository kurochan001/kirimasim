#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

"""Generates the matrix test of unsupported constructs of TEST_SUITE.md
("Mechanism matrix") in tests/cli/unsupported_matrix/.

  tools/gen_unsupported_matrix.py           # writes the files
  tools/gen_unsupported_matrix.py --check   # exit 1 if a file differs from what it would write

A construct that kirimasim does not implement yet is reported with its
position, and kirimasim ends with exit code 2 before anything runs; it is
never skipped or run in some other way (CLI.md 5). The diagnostics are
kirimasim's own, so they are checked here and not in tests/suite/
(TEST_SUITE.md 4).

One file per construct. The axis is the container (CLAUDE.md: the same
statement means the same wherever it runs): a statement or an expression
goes into an initial procedure, an always procedure, a final procedure, a
static task, an automatic task, a function, a branch of a fork and an
initial procedure in a generate block (the subroutines are called, each from
an initial procedure of its own); a construct with a timing control leaves
out the final procedure and the function. A module item goes into the top
module, a generate block and a module that the top instantiates. Ports,
arguments and the rest come once, as they are.

«» marks the position that an error line reports. tests/cli/run_cli_tests.py
runs each file and checks the exit code 2, an empty stdout and exactly
these lines (unsupported_matrix.stderr), in any order. Historical inputs in
unsupported_matrix.accepted instead require successful execution: silent,
or printing exactly an adjacent .expected file when there is one.
"""

from __future__ import annotations

import argparse
import re
import sys
from pathlib import Path

OUT = Path(__file__).resolve().parent.parent / "tests" / "cli"
NAME = "unsupported_matrix"
# The version of the source-generation rules below. Raise it when sources change.
VERSION = 27
# Historical inputs retained after their mechanisms become implemented.
# Acceptance, stdout and diagnostics are checked by the CLI runner.
ACCEPTED = {"specify_path", "net_delay", "alias_part", "alias_array", "alias_types", "alias_apart", "associative_display_p", "stream_with", "display_p", "port_inout_part", "net_port_meet_width_top", "net_port_meet_width_generate", "net_port_meet_width_instance", "net_port_meet_wired_top", "net_port_meet_wired_generate", "net_port_meet_wired_instance", "net_port_meet_tri0_top", "net_port_meet_tri0_generate", "net_port_meet_tri0_instance", "net_port_meet_array_top", "net_port_meet_array_generate", "net_port_meet_array_instance", "always_ff_expression", "disable_fork_block", "nonblocking_delay_index", "member_run_time_bit", "event_named_iff", "intra_delay_array", "fork_declaration",
            "automatic_in_fork", "event_var_index", "switch_mos", "switch_bidirectional", "nonblocking_event",
            "argument_ref_struct", "argument_struct_array", "automatic_struct_array",
            "array_slice", "output_array_slice", "randsequence", "process_variable",
            "stream_into_string", "unpack_into_string",
            # Forces of reals, initial values of arrays of nets, and containers of
            # structures that a method gives (10.6.2, 6.7.1, 13.5.1).
            "force_real", "net_unpacked_init", "array_result_structures",
            # Event controls on strings (9.4.2).
            "event_expression_string",
            "semaphore_variable", "sequence_declaration",
            # Commands of the host, run with --allow-system (20.17.1).
            "system_function",
            # Bit functions of values sized while the design runs (20.9).
            "count_dynamic",
            # A force of a net that a port connects (10.6.2, 23.3.3).
            "force_port_net",
            # P17 M5 (VALUE_SEMANTICS.md 3.9, 3.14 and 7.4; SIR_SPEC.md 5.8).
            "array_method_property", "bitstream_cast_literal", "fixed_rows_display_p", "fixed_rows_associative",
            "fixed_rows_order", "fixed_rows_two_dimensions", "fixed_rows_real",
            "fixed_rows_to_other_kind", "fixed_rows_element_ref", "parameter_struct_index",
            # Step T (13.5.2, SIR_SPEC.md 5.8).
            "property_ref",
            # Instance property updates (8.29, 10.4.2).
            "property_nonblocking",
            "fixed_rows_ref",
            # Handles by reference (8.4, 13.5.2, SIR_SPEC.md 5.8) and mailboxes
            # without a type parameter (15.4.9, SIR_SPEC.md 7.8).
            "argument_ref_class_element", "mailbox_variable",
            # Messages with fixed-size arrays (15.4, SIR_SPEC.md 7.8).
            "mailbox_array", "mailbox_struct_array", "mailbox_container_array",
            # ->> after an event control (15.5.1).
            "trigger_event_control",
            # Triggered states under an implicit sensitivity (SCHEDULER_SPEC.md 9.5).
            "sequence_triggered_implicit",
            # Kept values of real types (ASSERTION_COVERAGE_SPEC.md).
            "property_captured_real",
            # Functions that return containers of structures (13.4.1, SIR_SPEC.md 8).
            "structures_returned"}
# Former unsupported imports that the CLI runs against its scalar C fixture.
DPI_ACCEPTED = {"dpi_called_first", "dpi_c_name", "dpi_context", "dpi_generate", "dpi_int_function",
                "dpi_inout_open_array", "dpi_interface", "dpi_package", "dpi_pure", "dpi_task", "dpi_two_instances",
                "dpi_uncalled", "dpi_unit", "dpi_void_function"}
ACCEPTED.update(DPI_ACCEPTED)
# The standard output of accepted inputs that print (unsupported_matrix/<name>.expected).
EXPECTED = {
    "automatic_in_fork": "5\n", "dpi_called_first": "early\n", "dpi_c_name": "13\n",
    "dpi_generate": "inner\n", "dpi_int_function": "2\n", "dpi_interface": "poke\n",
    "dpi_inout_open_array": "filled 4\n",
    "dpi_context": "context top\n", "dpi_task": "cycles 3\n",
    "dpi_package": "-7 -7\n", "dpi_two_instances": "each\neach\n", "dpi_uncalled": "ran\n",
    "dpi_unit": "unit_level\n", "dpi_void_function": "41\n",
    "associative_display_p": "'{}\n" * 7, "fixed_rows_display_p": "'{}\n" * 7,
}

# The procedural containers: (name, text with {s}, takes a timing control).
PROC = [
    ("initial", "  initial begin\n{s}  end\n", True),
    ("always", "  always @(go) begin\n{s}  end\n", True),
    ("final", "  final begin\n{s}  end\n", False),
    ("task", "  task t_static;\n{s}  endtask\n  initial t_static();\n", True),
    ("auto", "  task automatic t_auto;\n{s}  endtask\n  initial t_auto();\n", True),
    ("function", "  function void f_call();\n{s}  endfunction\n  initial f_call();\n", False),
    ("fork", "  initial fork\n    begin\n  {s}    end\n  join\n", True),
    ("generate", "  if (1) begin : g\n    initial begin\n  {s}    end\n  end\n", True),
]

# (name, module declarations, statement, message, has a timing control);
# {c} in the statement is the container's name, for names that would clash.
STATEMENTS = [
    ("display_p", "  logic [3:0] v = 4'h5;\n", "$display(«»\"%p\", v);", "format specifier %p",
     False),
    ("display_d_string", "  string s = \"ab\";\n", "$display(\"%d\", «»s);", "%d of a string",
     False),
    ("system_function", "  int y;\n", "y = «»$system(\"exit 0\");",
     "system function $system", False),
    # What P17 M1 leaves out of the array methods (VALUE_SEMANTICS.md 7.9).
    ("array_index_dimension", "  int a[3][2], r[$];\n",
     "r = a.find_index with («»item.index(2) == 1);",
     "the index of another dimension of an array method's item", False),
    ("array_index_structure_key",
     "  typedef struct { int n; int m; } key_t;\n  int a[key_t];\n  key_t r[$];\n",
     "r = «»a.find_index with (item == 1);",
     "array method index of an unpacked structure key", False),
    # What P17 M4 leaves out of the bit-stream casts and the streams
    # (VALUE_SEMANTICS.md 7.4 and 8).
    ("bitstream_cast_literal", "  typedef byte four_t[4];\n  four_t f;\n",
     "f = «»four_t'(\"abc\");", "string literal for an array of bytes of another size", False),
    ("stream_into_record", "  struct { int n; byte b[2]; } s;\n  byte d[];\n",
     "«»s = {>>{d}};", "streaming of a value of this type", False),
    ("count_dynamic", "  int d[];\n  int y;\n",
     "y = «»$countones(d);", "streaming of a value of this type", False),
    ("unpack_into_const_property",
     "  class box; const int n = 1; endclass\n  box b;\n  int y;\n",
     "«»{>>{b}} = y;", "unpacking into property 'n' of class 'box'", False),
    ("unpack_into_records", "  struct { int n; byte b[]; } s[$];\n  byte y[$];\n",
     "«»{>>{s}} = y;", "unpacking into this target", False),
    ("bits_side_effects", "  int d[2][], i, y;\n", "y = «»$bits(d[i++]);",
     "$bits of an expression with side effects", False),
    # What dynamic arrays of fixed-size arrays do not take yet (SIR_SPEC.md 5.8).
    ("fixed_rows_other_kind", "  int a[][], d[][2];\n", "d = «»a;",
     "conversion between arrays whose elements are arrays of different kinds", False),
    ("fixed_rows_to_other_kind", "  int a[][], d[][2];\n", "a = «»d;",
     "conversion between arrays whose elements are arrays of different kinds", False),
    ("fixed_rows_display_p", "  int d[][2];\n", "$display(\"%p\", «»d);",
     "assignment-pattern formatting of a dynamic array of fixed-size arrays", False),
    ("array_sort_structures", "  typedef struct { int n; int m; } rec_t;\n  rec_t a[$];\n",
     "«»a.sort with (item.n);",
     "container of unpacked structures used as a whole here", False),
    ("array_result_structures",
     "  typedef struct { int n; int m; } rec_t;\n  rec_t a[$];\n"
     "  function automatic int count(rec_t v[$]);\n    return v.size();\n  endfunction\n  int y;\n",
     "y = «»count(a.find with (item.n == 1));",
     "a container of structures argument of this actual", False),
    ("array_method_property",
     "  class holder;\n    int a[3];\n  endclass\n  holder h = new;\n  int y;\n",
     "y = «»h.a.sum();", "array method on this source representation", False),
    # What P17 M5 leaves out of whole arrays and structures.
    ("property_ref", "  class holder;\n    int a[3];\n  endclass\n  holder h = new;\n"
     "  function automatic void take(ref int a[3]);\n    a[0]++;\n  endfunction\n",
     "«»take(h.a);", "reference to a class property", False),
    ("property_nonblocking",
     "  class holder;\n    int a[3];\n  endclass\n  holder h = new;\n  int v[3];\n",
     "«»h.a <= v;", "class property nonblocking or delayed target", True),
    ("fixed_rows_ref", "  int rows[][2];\n  int i;\n"
     "  function automatic void take(ref int a[2]);\n    a[0]++;\n  endfunction\n",
     "«»take(rows[i]);", "reference to a fixed-size array that a dynamic array holds", False),
    ("fixed_rows_element_ref", "  int rows[$][2];\n  int i;\n"
     "  function automatic void take(ref int a);\n    a++;\n  endfunction\n",
     "«»take(rows[i][1]);", "reference to an element of a fixed-size array that a container holds",
     False),
    ("fixed_rows_order", "  int rows[$][2];\n", "«»rows[0].sort();",
     "array method on this source representation", False),
    ("fixed_rows_order_effects", "  int rows[$][2];\n  int n;\n",
     "«»rows[0].sort with (item + n++);",
     "ordering an array of a container by a clause that may write", False),
    ("memory_slice_position", "  logic [7:0] rows[8];\n  int n;\n",
     "«»$readmemh(\"x.mem\", rows[n +: 2]);",
     "$readmemh of a slice at a position known only at run time", False),
    ("fixed_rows_fread", "  logic [7:0] rows[$][2];\n  int fd, n;\n",
     "n = «»$fread(rows[0], fd);", "$fread into a memory of this kind", False),
    ("structures_returned",
     "  typedef struct { int n; int m; } rec_t;\n  typedef rec_t list_t[$];\n  list_t a;\n"
     "  function automatic list_t give();\n    return a;\n  endfunction\n",
     "«»a = give();", "container of unpacked structures used as a whole here", False),
    ("structures_nonblocking",
     "  typedef struct { int n; int m; } rec_t;\n  rec_t a[$], b[$];\n",
     "«»a <= b;", "container of unpacked structures used as a whole here", True),
    ("associative_display_p", "  int m[string];\n", "$display(\"%p\", «»m);",
     "assignment-pattern formatting of this type", False),
    ("save", "", "«»$save(\"x.vcd\");", "system task $save", False),
    ("event_var_index", "  event ev[2];\n  int i;\n", "@(«»ev[i]);",
     "event selected by an index that is not constant", True),
    # The kernel evaluates a wait condition in the middle of another write.
    ("wait_writes",
     "  int k;\n  function bit wr();\n    k++;\n    return 1'b1;\n  endfunction\n",
     "«»wait (wr());", "wait condition that writes a variable or net", True),
    # Historical named-event iff input: now checked for acceptance.
    # Guards are evaluated only when their own event occurs.
    ("event_named_iff", "  event ev;\n  logic en = 1'b1;\n", "@(«»ev iff en);",
     "named event with iff", True),
    ("iff_writes",
     "  logic s;\n  int k;\n  function bit wr();\n    k++;\n    return 1'b1;\n  endfunction\n",
     "@(posedge s iff «»wr());", "iff condition that writes a variable or net", True),
    # An event expression, like an iff condition, is evaluated in the middle
    # of another write, so it writes nothing (SIR_SPEC.md 7.2).
    ("event_expression_writes",
     "  logic s;\n  int k;\n  function bit wr();\n    k++;\n    return s;\n  endfunction\n",
     "@(posedge «»wr());", "event expression that writes a variable or net", True),
    ("event_expression_string", "  string s;\n", "@(«»{s, \"a\"});",
     "event control on an expression of this type", True),
    ("stream_into_string", "  string s;\n  bit [15:0] a = 16'h4142;\n", "s = «»{>>{a}};",
     "streaming into this target", False),
    ("unpack_into_string", "  string s;\n", "«»{>>{s}} = 16'h4142;", "unpacking this stream",
     False),
    ("stream_with", "  byte arr[4];\n", "«»{>>{arr with [0:1]}} = 16'h0102;",
     "streaming with a with clause", False),
    ("array_slice", "  int a[4], b[2];\n", "«»b = a[1:2];",
     "assignment of this unpacked array value", False),
    ("intra_delay_array", "  int a[2], b[2];\n", "«»a = #1 b;",
     "intra-assignment timing control on this assignment", True),
    ("nonblocking_event", "  int a;\n  event e;\n", "«»a <= @(e) 1;",
     "nonblocking assignment with an event control", True),
    ("nonblocking_delay_index", "  int a[4];\n  int i = 1;\n", "«»a[i] <= #1 1;",
     "delayed nonblocking assignment to this target", True),
    ("value_plusargs_two", "  int a;\n", "void'(«»$value$plusargs(\"n=%d%d\", a));",
     "$value$plusargs with this format", False),
    ("member_run_time_bit", "  struct packed { logic [3:0] f; } sp;\n  int i = 1;\n",
     "«»sp.f[i] = 1'b1;", "a select known at run time of a member or a part", False),
    ("trigger_event_control", "  event e, e2;\n", "«»->> @(e2) e;",
     "->> with an event control", True),
    ("randsequence", "  int y;\n", "«»randsequence(main) main : { y = 1; }; endsequence",
     "randsequence statement", False),
    ("fork_declaration", "", "fork int «»k; join", "declarations in a fork block", True),
    ("disable_fork_block", "", "fork : fb_{c} #5; join_none «»disable fb_{c};",
     "disable of this block", True),
    ("force_real", "  real r;\n", "«»force r = 1.0;",
     "assign or force of a value that is not integral", False),
    ("force_unpacked_array", "  logic m[2];\n", "«»force m = '{1'b1, 1'b0};",
     "assignment to a whole unpacked array", False),
    ("parameter_struct_index",
     "  typedef struct { int a; } s_t;\n  localparam s_t P[2] = '{'{a: 1}, '{a: 2}};\n"
     "  int i = 1, y;\n", "y = «»P[i].a;",
     "parameter of type 'top.s_t$[0:1]' at a run-time index", False),
]

# (name, item, message): a module item.
ITEMS = [
    ("container_of_events", "typedef struct { event e; int v; } s_t;\n  s_t «»q[$];",
     "dynamic container element of type 'event'"),
    # Fixed-size arrays as elements of other arrays (SIR_SPEC.md 5.8).
    ("fixed_rows_two_dimensions", "int «»x[$][2][2];",
     "fixed dynamic-array row with this size or element type"),
    ("fixed_rows_real", "real «»x[][2];",
     "fixed dynamic-array row with this size or element type"),
    ("fixed_rows_associative", "int «»x[string][2];", "type 'int$[0:1]'"),
    ("fixed_rows_records", "typedef struct { int a; string s; } s_t;\n  s_t «»x[$][2];",
     "fixed dynamic-array row with this size or element type"),
    ("sequence_declaration", "logic sa, sb;\n  sequence «»sq; sa ##1 sb; endsequence",
     "sequence declaration"),
    # Sampled operands (ASSERTION_COVERAGE_SPEC.md, the item of that name).
    ("sampled_container_type",
     "bit ck;\n  string names[$];\n  check: assert property (@(posedge ck) «»names.size() == 0);",
     "a sampled container of this type"),
    ("sampled_assoc_initializer",
     "bit ck;\n  int m[int] = '{1: 2};\n  check: assert property (@(posedge ck) «»m[1] == 2);",
     "a sampled associative array with an initializer"),
    ("sampled_past_triggered",
     "bit ck, a;\n  sequence q; @(posedge ck) a; endsequence\n"
     "  check: assert property (@(posedge ck) $past(«»q.triggered) || 1);",
     "sampled operand of this form"),
    ("sampled_gate_index",
     "bit ck, a;\n  bit [3:0] m;\n  bit [1:0] k;\n"
     "  always @(posedge ck) $display(\"%0d\", $past(a, 1, «»m[k]));",
     "runtime selection in a sampled operand"),
    ("sampled_call_state",
     "bit ck, a;\n  function int f(bit x); if (x) f = 1; endfunction\n"
     "  check: assert property (@(posedge ck) «»f(a) < 2);",
     "a sampled function that may keep a value between calls"),
    ("sampled_call_other_bits",
     "bit ck, a;\n"
     "  function int f(bit x); bit [3:0] t; t[1:0] = {x, x}; f = t[3:2]; endfunction\n"
     "  check: assert property (@(posedge ck) «»f(a) < 2);",
     "a sampled function that may keep a value between calls"),
    ("sampled_call_other_path",
     "bit ck, a;\n"
     "  function int f(bit x); int t; if (x) t = 1; else f = 1; endfunction\n"
     "  check: assert property (@(posedge ck) «»f(a) < 2);",
     "a sampled function that may keep a value between calls"),
    ("sampled_call_recursive",
     "bit ck;\n  bit [3:0] a;\n"
     "  function int f(bit [3:0] x); if (x == 0) f = 0; else f = f(x - 1) + x; endfunction\n"
     "  check: assert property (@(posedge ck) «»f(a) < 999);",
     "a sampled function that may keep a value between calls"),
    ("sampled_call_other_local",
     "bit ck, a;\n  function int f(bit x); int t; t = x; f = h(0); endfunction\n"
     "  function int h(int y); h = f.t + y; endfunction\n"
     "  check: assert property (@(posedge ck) «»f(a) < 2);",
     "a sampled function that may keep a value between calls"),
    ("sampled_call_imported",
     "bit ck, a;\n  import \"DPI-C\" function int f(input int x);\n"
     "  check: assert property (@(posedge ck) «»f(a) == 0);",
     "a sampled call of an imported function that is not pure"),
    # Clocks of concurrent properties (ASSERTION_COVERAGE_SPEC.md, "Clocks of
    # concurrent properties").
    ("property_clock_assigned_event",
     "event e, f;\n  initial e = f;\n  check: assert property (@(«»e) 1);",
     "a clock that is an event variable with assignments"),
    ("procedural_history_clock",
     "bit a, b;\n  always @(posedge a) $display(\"%b\", «»$past(b, 1, , @(posedge (a & b))));",
     "sample history without a static packed clock"),
    ("property_clockvar_history",
     "bit ck, a;\n  clocking cb @(negedge ck); input a; endclocking\n"
     "  check: assert property (@(cb) $past(«»cb.a));",
     "a history of a clocking block input"),
    # Assertions started by procedures (ASSERTION_COVERAGE_SPEC.md, the
    # section of that name).
    ("property_captured_real",
     "bit ck;\n  initial begin\n    automatic real r = 1;\n"
     "    check: assert property (@(posedge ck) «»r > 0);\n  end",
     "a value of this type kept by a procedural assertion"),
    ("property_captured_string",
     "bit ck;\n  initial begin\n    automatic string r = \"x\";\n"
     "    check: assert property (@(posedge ck) «»r == \"x\");\n  end",
     "a value of this type kept by a procedural assertion"),
    ("property_captured_disable",
     "bit ck;\n  initial begin\n    automatic bit off = 0;\n"
     "    check: assert property (@(posedge ck) disable iff («»off) 1);\n  end",
     "a disable condition that reads a value of the procedure"),
    ("checker_free_enumeration",
     "bit ck;\n  typedef enum bit [1:0] {IDLE, BUSY, DONE} state_t;\n"
     "  checker watch(event clk);\n    rand state_t «»a;\n"
     "    assume property (@clk a != IDLE);\n  endchecker\n  watch w(posedge ck);",
     "a free variable of a checker of this type"),
    ("sequence_triggered_implicit",
     "bit ck, a;\n  logic y;\n  sequence done; @(posedge ck) a; endsequence\n"
     "  always_comb y = «»done.triggered;",
     "triggered in a function or under an implicit sensitivity"),
    ("object_triggered_implicit",
     "class box; event ready; endclass\n  box b;\n  logic y;\n"
     "  always_comb y = «»b.ready.triggered;",
     "triggered of an event that an argument or an object holds, under an implicit sensitivity"),
    # A built-in class has no place in the source; the report names the
    # variable.
    ("process_variable", "process «»pv;", "type 'std::process'"),
    ("hidden_virtual_signature",
     "class base;\n    virtual function int say(int n); return n; endfunction\n  endclass\n"
     "  class hidden extends base; int say; endclass\n"
     "  class again extends hidden;\n    function int «»say(string s); return 1; endfunction\n  endclass\n  again o = new;",
     "virtual method that differs from the virtual method 'say' of a class above it, which "
     "another member hides"),
    ("hidden_virtual_static",
     "class base;\n    virtual function int say(int n); return n; endfunction\n  endclass\n"
     "  class hidden extends base; int say; endclass\n"
     "  class again extends hidden;\n    static function int «»say(int n); return 1; endfunction\n  endclass\n  again o = new;",
     "virtual method that differs from the virtual method 'say' of a class above it, which "
     "another member hides"),
    ("mailbox_variable", "mailbox «»mb;", "type 'std::mailbox#(untyped)'"),
    ("mailbox_array", "typedef int two_t[2];\n  mailbox #(two_t) «»mb;",
     "mailbox of messages with fixed-size arrays"),
    ("mailbox_struct_array", "typedef struct { int n; int a[2]; } rec_t;\n  mailbox #(rec_t) «»mb;",
     "mailbox of messages with fixed-size arrays"),
    ("mailbox_container_array", "typedef struct { int n; int a[2][$]; } rec_t;\n"
     "  mailbox #(rec_t) «»mb;",
     "container of unpacked structures with array members of this type"),
    ("mailbox_records_array", "typedef struct { int k; } item_t;\n"
     "  typedef struct { int n; item_t a[2][$]; } rec_t;\n"
     "  mailbox #(rec_t) «»mb;", "mailbox of messages with arrays of containers"),
    ("semaphore_variable", "semaphore «»sm;", "type 'std::semaphore'"),
    ("net_delay", "wire #5 «»nd;\n  assign «»nd = 1'b1;", "net with a delay"),
    ("net_unpacked_init", "wire «»wa[2] = '{1'b0, 1'b1};", "assignment to a whole unpacked array"),
    ("alias_part", "wire [3:0] a, b;\n  «»alias a[1:0] = b[1:0];",
     "an alias of a part or a concatenation of nets"),
    ("alias_array", "wire w1[2], w2[2];\n  «»alias w1 = w2;", "an alias of an array of nets"),
    ("alias_types", "wire [3:0] a;\n  wire signed [3:0] b;\n  «»alias a = b;",
     "an alias of nets of different types or kinds"),
    ("alias_apart", "wire a, b, c, d;\n  alias a = b;\n  alias c = d;\n  «»alias a = c;",
     "an alias of nets that other aliases or ports joined apart"),
    # The iff of an always and an always_ff whose event control becomes the
    # process's triggers.
    ("iff_writes_trigger",
     "logic c, q, r;\n  int k;\n  function bit wr();\n    k++;\n    return 1'b1;\n  endfunction\n"
     "  always @(posedge c iff «»wr()) q = 1'b1;\n  always_ff @(posedge c iff «»wr()) r <= 1'b1;",
     "iff condition that writes a variable or net"),
    # always_ff keeps its event control as the process's triggers, which are
    # slot ranges.
    ("always_ff_expression", "logic c, d, q;\n  «»always_ff @(posedge (c & d)) q <= 1'b1;",
     "always_ff with an event control on an expression"),
    ("switch_mos", "wire a, b, c;\n  nmos «»n1(a, b, c);", "switch 'nmos'"),
    ("switch_bidirectional", "wire a, b;\n  tran «»t1(a, b);", "switch 'tran'"),
]

# (name, text, message): the whole file, as it is.
OTHERS = [
    ("specify_path",
     "module top(input a, output b);\n  assign b = a;\n  «»specify\n    (a => b) = 1;\n"
     "  endspecify\nendmodule\n", "specify block with path delays or timing checks"),
    ("port_inout_part",
     "module child(inout wire «»a);\nendmodule\n\nmodule top;\n  wire [1:0] w;\n"
     "  child c(.a(w[0]));\nendmodule\n", "inout port"),
    ("port_ref_select",
     "module child(ref logic a);\nendmodule\n\nmodule top;\n  logic x[4];\n  int i;\n"
     "  child c(.a(«»x[i]));\nendmodule\n", "ref port of an element that is chosen while the design runs"),
    ("force_port_net",
     "module child(input wire a);\nendmodule\n\nmodule top;\n  wire w;\n  child c(w);\n"
     "  initial «»force w = 1'b1;\nendmodule\n", "assign or force of a net connected through a port"),
    ("argument_ref_class_element",
     "module top;\n  class item;\n    int n;\n  endclass\n  item q[$];\n"
     "  function automatic void f(ref item r);\n    r = new;\n  endfunction\n"
     "  initial begin\n    q.push_back(null);\n    «»f(q[0]);\n  end\nendmodule\n",
     "reference to an element of a class type in a queue or dynamic array"),
    ("argument_ref_struct",
     "module top;\n  typedef struct { int a; } s_t;\n  s_t s;\n"
     "  task automatic t(ref s_t «»r);\n    r.a = 1;\n  endtask\n  initial t(s);\nendmodule\n",
     "argument 'r' of an array of structures or a ref structure"),
    ("argument_struct_array",
     "module top;\n  typedef struct { int a; } s_t;\n  s_t s[2];\n"
     "  task automatic t(input s_t «»r[2]);\n  endtask\n  initial t(s);\nendmodule\n",
     "argument 'r' of an array of structures or a ref structure"),
    ("automatic_struct_array",
     "module top;\n  typedef struct { int a; } s_t;\n  task automatic t;\n    s_t «»arr[2];\n"
     "    arr[0].a = 1;\n  endtask\n  initial t();\nendmodule\n",
     "automatic unpacked array in a structure or of structures"),
    ("automatic_in_fork",
     "module top;\n  task automatic t;\n    int x = 5;\n    fork\n      $display(\"%0d\", «»x);\n"
     "    join_none\n  endtask\n  initial t();\nendmodule\n", "automatic variable 'x' here"),
    # An empty connection of a UDP: the last input, an input in the middle and
    # the output; in the top module, an instance array (one line: a place and
    # message are reported once, CLI.md 5), a generate block and an
    # instantiated module.
    ("udp_unconnected",
     "primitive p(output y, input a, b);\n  table\n    1 ? : 1;\n    0 0 : 0;\n  endtable\n"
     "endprimitive\n\nmodule sub;\n  wire y;\n  p «»u(y, 1'b1, );\nendmodule\n\nmodule top;\n"
     "  wire y;\n  wire [1:0] ys;\n  reg [1:0] a = 2'b11;\n  p «»u(y, , 1'b0);\n"
     "  p «»row[1:0](ys, a, );\n  if (1) begin : g\n    p «»v(, 1'b0, 1'b1);\n  end\n"
     "  sub s();\n  initial #1 $display(\"%b %b\", y, ys);\nendmodule\n",
     "a UDP instance with an unconnected port"),
    ("output_array_slice",
     "module top;\n  logic [7:0] m [0:3];\n  task automatic t(output logic [7:0] o [0:1]);\n"
     "    o[0] = 1;\n    o[1] = 2;\n  endtask\n  initial «»t(m[1:2]);\nendmodule\n",
     "an output or inout array argument of this actual"),
    ("deferred_waiting_task",
     "module top;\n  task t;\n    #1;\n  endtask\n  initial «»assert #0 (0) else t();\nendmodule\n",
     "deferred assertion whose action is a task that may wait"),
]
# Drivers of a net that meet through a port between nets resolve on one net
# (VALUE_SEMANTICS.md 5.3). A static partial port between plain four-state
# nets of one kind and width keeps its strengths; the other shapes are
# reported at the connection until the nets are merged: a wired net, a
# tri0 net, a connection of another width and an element of an array of
# nets. Each in the top module, a generate block and an instantiated module.
NET_PORT_SHAPES = [
    ("wired", "module child(output wand o);\n  assign o = 1'b0;\nendmodule\n",
     "wand [1:0] w;\n  assign w[1] = 1'b1;", "w[1]"),
    ("tri0", "module child(output tri0 o);\n  assign o = 1'bz;\nendmodule\n",
     "wire [1:0] w;\n  assign w[1] = 1'bz;", "w[1]"),
    ("width", "module child(output wire [1:0] o);\n  assign o = 2'b00;\nendmodule\n",
     "wire [2:0] w;\n  assign w = 3'b111;", "w[2:0]"),
    ("array", "module child(output wire o);\n  assign o = 1'b0;\nendmodule\n",
     "wire w[2];\n  assign w[1] = 1'b1;", "w[1]"),
]


def net_port_file(child: str, net: str, outer: str, container: str) -> str:
    use = f"{net}\n  child c(.o(«»{outer}));"
    if container == "top":
        return f"{child}\nmodule top;\n  {use}\nendmodule\n"
    if container == "generate":
        return (f"{child}\nmodule top;\n  if (1) begin : g\n    {use.replace(chr(10), chr(10) + '  ')}"
                f"\n  end\nendmodule\n")
    return f"{child}\nmodule mid;\n  {use}\nendmodule\n\nmodule top;\n  mid m();\nendmodule\n"


OTHERS += [
    (f"net_port_meet_{shape}_{container}", net_port_file(child, net, outer, container),
     f"drivers of the net '{scope}.w' that meet through a port")
    for shape, child, net, outer in NET_PORT_SHAPES
    for container, scope in [("top", "top"), ("generate", "top.g"), ("instance", "top.m")]
]
OTHERS += [
    # Import declarations across scopes (35.5). The scalar functions have C fixtures.
    (f"dpi_{name}", text, f"DPI-C import '{sub}'") for name, text, sub in [
        ("void_function",
         "module top;\n  import \"DPI-C\" function void «»get(output int x);\n  int v = 7;\n"
         "  initial begin\n    get(v);\n    $display(\"%0d\", v);\n  end\nendmodule\n", "get"),
        ("int_function",
         "module top;\n  import \"DPI-C\" function int «»add_one(input int x);\n"
         "  initial $display(\"%0d\", add_one(1));\nendmodule\n", "add_one"),
        ("task",
         "module top;\n  import \"DPI-C\" task «»wait_cycles(input int n);\n"
         "  initial wait_cycles(3);\nendmodule\n", "wait_cycles"),
        ("pure",
         "module top;\n  import \"DPI-C\" pure function int «»twice(input int x);\n"
         "  int v;\n  initial v = twice(2);\nendmodule\n", "twice"),
        ("context",
         "module top;\n  import \"DPI-C\" context task «»ctx();\n  initial ctx();\nendmodule\n",
         "ctx"),
        ("c_name",
         "module top;\n  import \"DPI-C\" c_get = function int «»get();\n"
         "  initial $display(\"%0d\", get());\nendmodule\n", "get"),
        ("inout_open_array",
         "module top;\n  import \"DPI-C\" function void «»fill(inout int a[]);\n"
         "  int m [0:3];\n  initial fill(m);\nendmodule\n", "fill"),
        ("uncalled",
         "module top;\n  import \"DPI-C\" function void «»never();\n"
         "  initial $display(\"ran\");\nendmodule\n", "never"),
        ("called_first",
         "module top;\n  initial early();\n  import \"DPI-C\" function void «»early();\n"
         "endmodule\n", "early"),
        ("package",
         "package p;\n  import \"DPI-C\" function int «»from_c();\nendpackage\n\n"
         "module top;\n  import p::*;\n  initial $display(\"%0d %0d\", p::from_c(), from_c());\n"
         "endmodule\n", "from_c"),
        ("unit",
         "import \"DPI-C\" function void «»unit_level();\n\nmodule top;\n"
         "  initial unit_level();\nendmodule\n", "unit_level"),
        ("interface",
         "interface bus;\n  import \"DPI-C\" function void «»poke();\nendinterface\n\n"
         "module top;\n  bus b();\n  initial b.poke();\nendmodule\n", "poke"),
        ("generate",
         "module top;\n  if (1) begin : g\n    import \"DPI-C\" function void «»inner();\n"
         "    initial inner();\n  end\nendmodule\n", "inner"),
        ("two_instances",
         "module sub;\n  import \"DPI-C\" function void «»each();\n  initial each();\n"
         "endmodule\n\nmodule top;\n  sub a();\n  sub b();\nendmodule\n", "each"),
    ]
]

# (name, declarations, statement, whole error text): an error, not an
# unsupported construct (SYSTEM_TASKS.md 6.3), in every container.
ERRORS = [
    # slang checks the format of $sscanf itself (slang ee345d42).
    ("sscanf_fewer_targets", "  int a;\n", "void'($sscanf(\"1 2\", \"%d «»%d\", a));",
     "no argument provided for '%d' format specifier [-Wformat-no-arg]"),
    ("sscanf_specifier", "  int a;\n", "void'($sscanf(\"1\", \"«»%q\", a));",
     "unknown format specifier '%q'"),
    # A % with no conversion after it (SYSTEM_TASKS.md 3.1).
    ("format_percent_end", "", "$display(«»\"100%\");", "format has a % without a conversion"),
    ("format_percent_width", "  logic [3:0] v = 4'h5;\n", "$display(«»\"%5\", v);",
     "format has a % without a conversion"),
    # A constant format that is not a literal, whose arguments slang does not
    # count (SYSTEM_TASKS.md 3.13).
    ("sformatf_const_too_few", "  localparam string F = \"%0d-%0h\";\n  string s;\n  int a;\n",
     "s = $sformatf(«»F, a);", "no argument for the format's %h"),
    ("sformat_const_too_many", "  localparam string F = \"%0d\";\n  string s;\n  int a;\n",
     "$sformat(s, F, a, «»a);", "too many arguments for the format"),
]


def header() -> str:
    return f"// Generated by tools/gen_unsupported_matrix.py (version {VERSION}); do not edit.\n"


def statement_file(decl: str, stmt: str, timing: bool) -> str:
    body = "module top;\n  event go;\n" + decl
    for container, text, ok in PROC:
        if timing and not ok:
            continue
        body += text.format(s=f"    {stmt.replace('{c}', container)}\n")
    return body + "endmodule\n"


def item_file(item: str) -> str:
    return (f"module sub;\n  {item}\nendmodule\n\n"
            f"module top;\n  {item}\n  if (1) begin : g\n    {item.replace(chr(10), chr(10) + '  ')}\n"
            f"  end\n  sub s();\nendmodule\n")


def mark(path: str, text: str, message: str):
    """The file without its marks, and the error lines they stand for."""
    lines, errors = [], []
    for number, line in enumerate(text.splitlines(), 1):
        while m := re.search("«»", line):
            errors.append(f"{NAME}/{path}:{number}:{m.start() + 1}: error: {message}")
            line = line[:m.start()] + line[m.end():]
        lines.append(line)
    return "\n".join(lines) + "\n", errors


def unsupported(what: str) -> str:
    return f"unsupported: {what} (not implemented yet)"


def files():
    out, errors = {}, []

    def add(name, text, message):
        path = f"{name}.sv"
        sv, errs = mark(path, header() + text, message)
        out[f"{NAME}/{path}"] = sv
        if name not in ACCEPTED:
            errors.extend(errs)

    for name, decl, stmt, what, timing in STATEMENTS:
        add(name, statement_file(decl, stmt, timing), unsupported(what))
    for name, decl, stmt, what in ERRORS:
        add(name, statement_file(decl, stmt, False), what)
    for name, item, what in ITEMS:
        add(name, item_file(item), unsupported(what))
    for name, text, what in OTHERS:
        add(name, text, unsupported(what))
    for name, text in EXPECTED.items():
        out[f"{NAME}/{name}.expected"] = text
    # 7.10.1, 13.5.2: taking the reference is silent. The increment
    # writes through it while the outer queue is empty.
    name = "fixed_rows_element_ref"
    path = f"{NAME}/{name}.sv"
    number, line = next((i, line) for i, line in enumerate(out[path].splitlines(), 1)
                        if "a++;" in line)
    out[f"{NAME}/{name}.warnings"] = (
        f"{path}:{number}:{line.index('a++') + 1}: warning: "
        "write to an invalid queue index is ignored\n")
    # The approved accepted partial-port inputs retain strict slang's port
    # coercion warning and source note. Derive positions from unchanged
    # generated source; do not suppress warnings to make acceptance silent.
    for shape, container in ((shape, container) for shape in ("array", "wired", "tri0", "width")
                             for container in ("top", "generate", "instance")):
        name = f"net_port_meet_{shape}_{container}"
        if name not in ACCEPTED:
            continue
        path = f"{NAME}/{name}.sv"
        source = out[path].splitlines()
        warning = next((i, line) for i, line in enumerate(source, 1) if "child c(" in line)
        note = next((i, line) for i, line in enumerate(source, 1) if "assign w" in line)
        diagnostics = []
        for (number, line), message in [
            (warning, "warning: output port connected to net 'w' coerced to 'inout' because "
                      "the net has other drivers [-Wport-coercion]"),
            (note, "note: driven here"),
        ]:
            token = (re.search(r"\.o\(([^)]+)\)", line).group(1) if "child c(" in line
                     else re.search(r"assign ([^ =]+)", line).group(1))
            column = line.index(token)
            diagnostics += [f"{path}:{number}:{column+1}: {message}", line,
                            " " * column + "^" + "~" * (len(token)-1)]
        out[f"{NAME}/{name}.warnings"] = "\n".join(diagnostics) + "\n"
    out[f"{NAME}.accepted"] = "\n".join(sorted(ACCEPTED)) + "\n"
    out[f"{NAME}.stderr"] = "\n".join(sorted(errors)) + "\n"
    return out


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--check", action="store_true")
    args = ap.parse_args()
    want = files()
    bad = 0
    if args.check:
        have = {f"{NAME}/{p.name}" for p in (OUT / NAME).glob("*.sv")}
        for extra in sorted(have - set(want)):
            print(f"gen_unsupported_matrix: tests/cli/{extra} is not generated; remove it",
                  file=sys.stderr)
            bad += 1
    else:
        (OUT / NAME).mkdir(exist_ok=True)
    for name, text in want.items():
        path = OUT / name
        if args.check:
            if not path.exists() or path.read_text(encoding="utf-8") != text:
                print(f"gen_unsupported_matrix: tests/cli/{name} is out of date; run "
                      "tools/gen_unsupported_matrix.py", file=sys.stderr)
                bad += 1
        else:
            path.write_text(text, encoding="utf-8")
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
