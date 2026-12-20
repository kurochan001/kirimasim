#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

"""References into objects (13.5.2, SIR_SPEC 5.8).

Cross field types and selections with ordinary calls, suspension, methods
and mailbox output. Reach each object by an indexed handle and through a
second object. Rebind during waits and allocate enough objects to collect
unreachable ones. One design leaves the reference as the only root.
"""

import itertools

from target_matrix import design, generate

PREFIX = "property_reference_"
# Type, initial expression, written expression, default at an invalid index.
TYPES = {"int": ("int", "5", "21", "0"),
         "wide": ("logic [128:0]", "129'h4321", "129'h1_0000000000000000_0000000000000123", "'x"),
         "real": ("real", "0.5", "1.25", "0.0"),
         "shortreal": ("shortreal", "0.5", "1.25", "0.0"),
         "string": ("string", '"old"', '"new"', '""')}
FIELDS = ("x", "a[1]", "r.x", "r.a[1]")
PATHS = {"array": ("obj[at()]", "obj[0]"), "nested": ("links[at()].item", "links[0].item")}
CALLS = ("function", "task", "wait", "method", "mailbox")


def reference(kind, path, call):
    typ, old, new, default = TYPES[kind]
    name = f"{PREFIX}{kind}_{path}_{call}"
    receiver, handle = PATHS[path]
    equality = "===" if kind == "wide" else "=="
    lines = [f"typedef {typ} value_t;",
             "typedef struct {value_t x; value_t a[0:2];} record_t;",
             "class box; value_t x; value_t a[0:2]; record_t r; endclass",
             "class link; box item; endclass",
             "class worker;",
             "  function void set_value(ref value_t v); v = " + new + "; endfunction",
             "endclass", "module top;", "  box obj[1], kept;", "  link links[1];",
             "  worker w = new;", "  int calls, invalid = 4;",
             "  function int at(); calls++; return 0; endfunction",
             "  function automatic logic probe(const ref value_t v);",
             f"    return v {equality} {default};", "  endfunction",
             "  function automatic void give(ref value_t v);",
             f"    v = {new};", "  endfunction",
             "  task automatic put(ref value_t v);", f"    v = {new};", "  endtask"]
    if call == "mailbox":
        lines.append("  mailbox #(value_t) mb = new;")
    if call == "wait":
        lines += ["  task automatic delayed(ref value_t v);", "    #2;",
                  f"    v = {new};", "    #1;", f'    $display("held %0d", v == {new});',
                  "  endtask"]
    lines += ["  initial begin", "    links[0] = new;"]
    expected = []
    for field in FIELDS:
        place = f"{receiver}.{field}"
        lines += [f"    {handle} = new; kept = {handle};",
                  f"    kept.{field} = {old}; calls = 0;"]
        if call in ("wait", "mailbox"):
            action = "delayed" if call == "wait" else "mb.get"
            lines += ["    fork", f"      {action}({place});", "      begin", "        #1;",
                      f"        {handle} = new; {handle}.{field} = {old};"]
            if call == "mailbox":
                lines.append(f"        mb.put({new});")
            else:
                expected.append("held 1")
            lines += ["      end", "    join"]
            check = f"{handle}.{field} == {old}"
        else:
            action = {"function": "give", "task": "put", "method": "w.set_value"}[call]
            lines.append(f"    {action}({place});")
            check = f"{handle} == kept"
        lines.append(f'    $display("{field} %0d %0d %0d", kept.{field} == {new}, {check}, calls);')
        expected.append(f"{field} 1 1 1")
    lines += [f"    {handle}.a[0] = {old}; give({handle}.a[invalid]);",
              f'    $display("outside %0d %0d", probe({handle}.a[invalid]), {handle}.a[0] == {old});',
              "  end", "endmodule"]
    expected.append("outside 1 1")
    yield from design(name, f"Property reference, {kind} field, {path} access, {call} call",
                      "13.5.2 7.4.5 15.4", lines, expected)


def cases():
    for kind, path, call in itertools.product(TYPES, PATHS, CALLS):
        yield from reference(kind, path, call)
    lines = ["class box; int a[2]; int q[$]; endclass", "module top;", "  box obj = new;",
             "  task automatic write_later(ref int v, ref int q[$]);",
             "    #2; v += 10; q.push_back(v);",
             '    #2; $display("%0d %0d %0d", v, q[0], q[1]);', "  endtask",
             "  task automatic churn();", "    box fresh;",
             "    for (int i = 0; i < 20000; i++) begin fresh = new; fresh.q = '{i}; end",
             "  endtask", "  initial begin", "    obj.a[1] = 4; obj.q = '{2};",
             "    fork", "      write_later(obj.a[1], obj.q);",
             "      begin #1; obj = null; churn(); #2; churn(); end", "    join",
             "  end", "endmodule"]
    yield from design(PREFIX + "lifetime", "Only the task references retain the object across GC",
                      "13.5.2 8.7", lines, ["14 2 14"])
    lines = ["class box; int x; endclass", "module top;", "  box obj = new;",
             "  task automatic take(ref static int x); x++; endtask",
             "  initial take(obj.x);", "endmodule"]
    yield from design(PREFIX + "static", "A class property cannot be a ref static argument",
                      "13.5.2", lines, [], reject=("ref static requires static storage", "obj.x",
                      "cannot pass automatic variables or elements of dynamically sized arrays "
                      "to 'ref static' argument"))


if __name__ == "__main__":
    generate(PREFIX, cases())
