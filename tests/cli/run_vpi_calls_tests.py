#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""The calls of the object model (IEEE 1800-2023 37.42): vpiFuncType of every function and
system function, vpiUserDefn of every method and system call, and the registration of
a call that an application has registered, for a call that is an argument, the right side
of an assignment, or a statement."""
import sys

import vpi_designs

DECLARED = """class k;
  function int f(); return 1; endfunction
  static function real r(); return 1.5; endfunction
  virtual task t(); endtask
endclass
module top;
  int n; real r; time t; logic [11:0] v; string s; int q[$]; k o = new;
  function automatic int fi(); return 1; endfunction
  function automatic integer fg(); return 1; endfunction
  function automatic real fr(); return 1; endfunction
  function automatic shortreal fh(); return 1; endfunction
  function automatic time ft(); return 1; endfunction
  function automatic logic [6:0] fl(); return 1; endfunction
  function automatic logic signed [6:0] fs(); return 1; endfunction
  function automatic byte fb(); return 1; endfunction
  function automatic string fn(); return ""; endfunction
  function automatic k fk(); return o; endfunction
  function automatic void fv(); endfunction
  task automatic tk(); endtask
"""
USER, SYSTEM, METHOD = "vpiFuncCall", "vpiSysFuncCall", "vpiMethodFuncCall"
# The call, the variable that takes its value, and what VPI says of it.
FUNCTIONS = [
    ("fi()", "n", f"{USER} vpiIntFunc -"), ("fg()", "n", f"{USER} vpiIntFunc -"),
    ("fr()", "r", f"{USER} vpiRealFunc -"), ("fh()", "r", f"{USER} vpiRealFunc -"),
    ("ft()", "t", f"{USER} vpiTimeFunc -"), ("fl()", "v", f"{USER} vpiSizedFunc -"),
    ("fs()", "v", f"{USER} vpiSizedSignedFunc -"), ("fb()", "n", f"{USER} vpiSizedSignedFunc -"),
    ("fn()", "s", f"{USER} vpiOtherFunc -"), ("fk()", "o", f"{USER} vpiOtherFunc -"),
    ("$time", "t", f"{SYSTEM} vpiTimeFunc user 0"),
    ("$realtime", "r", f"{SYSTEM} vpiRealFunc user 0"),
    ("$random", "n", f"{SYSTEM} vpiIntFunc user 0"), ("$clog2(8)", "n", f"{SYSTEM} vpiIntFunc user 0"),
    ("$sqrt(2.0)", "r", f"{SYSTEM} vpiRealFunc user 0"),
    ('$sformatf("x")', "s", f"{SYSTEM} vpiOtherFunc user 0"),
    ("$unsigned(v)", "v", f"{SYSTEM} vpiSizedFunc user 0"),
    ("$int", "n", f"{SYSTEM} vpiIntFunc user 1 $int $int"),
    ("$real", "r", f"{SYSTEM} vpiRealFunc user 1 $real $real"),
    ("$time_", "t", f"{SYSTEM} vpiTimeFunc user 1 $time_ $time_"),
    ("$sized", "v", f"{SYSTEM} vpiSizedFunc user 1 $sized $sized"),
    ("$signed_", "v", f"{SYSTEM} vpiSizedSignedFunc user 1 $signed_ $signed_"),
    ("k::r()", "r", f"{USER} vpiRealFunc -"), ("o.f()", "n", f"{METHOD} - user 1"),
    ("q.size()", "n", f"{METHOD} - user 0"), ("s.len()", "n", f"{METHOD} - user 0"),
    ("o.randomize()", "n", f"{METHOD} - user 0"),
]
STATEMENTS = [
    ("fv()", f"{USER} vpiOtherFunc -"), ("tk()", "vpiTaskCall - -"),
    ('$write("")', "vpiSysTaskCall - user 0"), ("$task", "vpiSysTaskCall - user 1 $task $task"),
    ("o.t()", "vpiMethodTaskCall - user 1"), ("q.delete()", f"{METHOD} - user 0"),
]


def design():
    text = DECLARED + "  initial begin : table_\n"
    line = text.count("\n") + 1
    rows = [f"{to} = {call};" for call, to, _ in FUNCTIONS] + [f"{call};" for call, _ in STATEMENTS]
    said = [what for *_, what in FUNCTIONS] + [what for _, what in STATEMENTS]
    text += "".join(f"    {row}\n" for row in rows)
    here = line + len(rows)
    # An object cannot be the argument of a system task.
    given = [(call, what) for call, _, what in FUNCTIONS if call != "fk()"]
    text += f"    $calls({', '.join(call for call, _ in given)}, n);\n  end\nendmodule\n"
    return text, (["arguments"] + [f"{here} {what}" for _, what in given] + ["statements"]
                  + [f"{line + n} {what}" for n, what in enumerate(said)]
                  + [f"{here} vpiSysTaskCall - user 1 $calls $calls"])


if __name__ == "__main__":
    sys.exit(vpi_designs.main(__doc__, "calls", {"calls": design()}))
