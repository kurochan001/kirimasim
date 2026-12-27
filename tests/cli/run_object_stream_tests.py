#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

"""What objects in streams do beyond the generated matrix (IEEE 1800-2023
11.4.14.1, 11.4.14.3, 6.24.3; VALUE_SEMANTICS.md 8): properties that cannot be
streamed, in the class of the handle and in one derived from it, objects of
the library, casts, $bits, a cycle of objects, an object that is met twice, the
order of evaluation, and events. In both tiers, from the source and from SIR.
"""

import argparse
import subprocess
import sys
import tempfile
from pathlib import Path

SKIPPED = {"x": 2, "n": 1}
PLAIN = "class c; byte a = 8'h11; endclass\n  "
FIXED = (PLAIN + "class k extends c; const byte n = 8'h77; byte z = 8'h22; endclass\n  "
         "c h; k o = new; bit [23:0] r;\n  ")
REAL = (PLAIN + "class k extends c; real x = 1.5; byte z = 8'h22; endclass\n  "
        "c h; k o = new; bit [23:0] r;\n  ")
# Name: the design, its exit code, its output, a text on standard error; the
# text of a skipped property comes once for each stream that skips it.
CASES = {
    # A derived class whose own properties cannot be streamed: the class of the
    # handle does not tell, so they are skipped, with an error (11.4.14.1).
    "real_of_derived": (REAL + """initial begin h = o; r = {>>{h}}; $display("%h", r);
    {>>{h}} = 24'h334455; $display("%h %h %.1f", o.a, o.z, o.x); end""",
                        0, ["112200", "33 44 1.5"],
                        "a stream skips property 'x' of class 'k' [top.k @"),
    "const_of_derived": (FIXED + """initial begin h = o; r = {>>{h}}; $display("%h", r);
    {>>{h}} = 24'h334455; $display("%h %h %h", o.a, o.n, o.z); end""",
                         0, ["117722", "33 77 44"], "a stream skips property 'n' of class 'k'"),
    # The same class as that of the handle.
    "const_target": (FIXED + "initial {>>{o}} = r;", 2, [],
                     "unsupported: unpacking into property 'n' of class 'k'"),
    "const_operand": (FIXED + 'initial begin r = {>>{o}}; $display("%h", r); end', 0, ["117722"],
                      ""),
    "const_of_base": (FIXED + """class u extends k; byte y; endclass
  u v = new; initial {>>{v}} = r;""", 2, [],
                      "unsupported: unpacking into property 'n' of class 'k'"),
    "const_of_member": (FIXED + """class u; k one; endclass
  u v = new; initial {>>{v}} = r;""", 2, [],
                        "unsupported: unpacking into property 'n' of class 'k'"),
    # The objects of a range whose bounds the run gives take their bits before
    # what comes after them, which gets the rest.
    "range_before_rest": (PLAIN + """c a[3]; int i = 1; byte q[$];
  initial begin foreach (a[k]) a[k] = new;
    {>>{a with [i:2], q}} = 40'h2233445566;
    $display("%h %h %h %p", a[0].a, a[1].a, a[2].a, q); end""",
                          0, ["11 22 33 '{68, 85, 102}"], ""),
    # A mailbox is an object, whose members are its own.
    "library_object": ("""class c; mailbox #(int) m = new; byte v = 8'h4d; endclass
  c h = new; bit [15:0] r;
  initial begin void'(h.m.try_put(5)); r = {>>{h}}; $display("%h %0d", r, h.m.num()); end""",
                       0, ["4d00 1"], ""),
    "cast": (PLAIN + """class d extends c; shortint b = 16'h2233; endclass
  typedef bit [7:0] bytes[]; c h; d o = new; bytes q; bit [7:0] x;
  initial begin h = new; x = byte'(h); q = bytes'(o);
    $display("%h %0d %0d %p", x, $bits(h), $bits(o), q); end""",
             0, ["11 8 24 '{17, 34, 51}"], ""),
    "static_bits": ("""class c; static int made; byte a = 8'h11; local static real x; endclass
  c h = new; byte b; initial begin b = byte'(h); $display("%h %0d", b, $bits(h)); end""",
                    0, ["11 8"], ""),
    "null_cast": (PLAIN + "c h; byte x; initial begin x = byte'(h); $display(\"no\"); end",
                  2, [], ""),
    # A cycle of objects has no result (11.4.14.1): the depth of calls ends it.
    "cycle": ("""class c; c next; byte a = 1; endclass
  c h = new; bit [7:0] r;
  initial begin h.next = h; r = {>>{h}}; $display("no"); end""", 6, [],
              "calls nested more than 10000 deep"),
    # An object that two handles name is streamed for each of them.
    "twice": (PLAIN + """c h = new, g = h; bit [15:0] r; byte x;
  initial begin r = {>>{h, g}}; $display("%h", r); {>>{h, g, x}} = 24'h010203;
    $display("%h %h", h.a, x); end""", 0, ["1111", "02 03"], ""),
    # The class of the object, also when a handle of the base is all there is.
    "deep": (PLAIN + """class d extends c; byte b = 8'h22; endclass
  class e extends d; string s = "xy"; endclass
  class u; c one, two; endclass
  u v = new; e o = new; bit [63:0] r; byte t;
  initial begin v.two = o; r = {>>{v}}; $display("%h", r);
    {>>{v, t}} = 48'h01_02_41_42_43_05; $display("%h %h %s %h", o.a, o.b, o.s, t); end""",
             0, ["1122787900000000", "01 02 ABC 05"], ""),
    # What waits on a property sees what a stream writes.
    "event_on_property": (PLAIN + """c h = new; initial @(h.a) $display("%h at %0d", h.a, $time);
  initial #3 {>>{h}} = 8'h5a;""", 0, ["5a at 3"], ""),
    # The handles are read before anything is written.
    "handle_in_written": (PLAIN + """class u; c one; int n; endclass
  u v = new; int n; initial begin v.one = new; {>>{n, v}} = {32'd7, 8'h42, 32'd9};
    $display("%0d %h %0d", n, v.one.a, v.n); end""", 0, ["7 42 9"], ""),
    "function_of_handles": (PLAIN + """c h = new; int calls;
  function automatic c give(); calls++; return h; endfunction
  bit [15:0] r; initial begin r = {>>{give(), give()}}; $display("%h %0d", r, calls); end""",
                            0, ["1111 2"], ""),
    "records": ("""class c; byte a; endclass
  typedef struct { c h; byte q[$]; } r_t; r_t all[2]; byte x;
  initial begin all[0].h = new; all[1].h = new;
    {>>{all, x}} = 40'h0102030405; $display("%h %p %h %p %h", all[0].h.a, all[0].q, all[1].h.a,
      all[1].q, x); end""", 0, ["01 '{2, 3} 04 '{} 05"], ""),
    "nested_target": (PLAIN + """c h = new; byte x;
  initial {>>{x, {<<{h}}}} = 16'h1234;""", 2, [],
                      "unpacking a nested stream with dynamically sized data"),
}


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("kirimasim", type=lambda p: str(Path(p).resolve()))
    exe = ap.parse_args().kirimasim
    bad, count = [], 0
    with tempfile.TemporaryDirectory() as folder:
        def run(*args):
            return subprocess.run([exe, *args], cwd=folder, capture_output=True, text=True,
                                  timeout=120, check=False)
        for name, (text, code, lines, error) in CASES.items():
            (Path(folder) / "x.sv").write_text(
                f"`timescale 1ns/1ns\nmodule top;\n  {text}\nendmodule\n")
            models = ["x.sv"]
            dump = run("--dump-sir=1", "x.sv")
            if dump.returncode == 0:
                (Path(folder) / "x.sir").write_text(dump.stdout)
                models.append("--load-sir=x.sir")
            for tier in ("vm", "native"):
                for model in models:
                    ran = run(f"--tier={tier}", model)
                    count += 1
                    if (ran.returncode != code or ran.stdout.splitlines() != lines
                            or error not in ran.stderr
                            or error.startswith("a stream skips")
                            and ran.stderr.count(error) != SKIPPED[error[25]]):
                        bad.append(f"{name} {tier} {model}: exit code {ran.returncode}, "
                                   f"{ran.stdout.splitlines()} {ran.stderr[-300:]}")
    for line in bad:
        print(line, file=sys.stderr)
    print(f"objects in streams: {count} runs, {len(bad)} failed")
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
