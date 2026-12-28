#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""Check the products of `kirimasim lib-create` (CLI.md 1, LIB_EXPORT_SPEC.md).

The products are the wrapper, the header and the two libraries. The
libraries hold only the five entries of LIB_EXPORT_SPEC 5 as visible
symbols, a C host drives them through the header, the shared and the static
library give the same output, and the refusals of LIB_EXPORT_SPEC 2 and the
options that lib-create does not take end with exit code 2 and no products.
"""

import argparse
from pathlib import Path
import platform
import shlex
import shutil
import subprocess
import sys
import tempfile
import time

MAC = platform.system() == "Darwin"
SHARED = ".dylib" if MAC else ".so"
ENTRIES = ("abi", "create", "eval", "finish", "destroy")
SANITIZER_SYMBOLS = ("asan_", "tsan_", "ubsan_", "msan_", "sanitizer_")

COUNTER = """module counter(input logic clk, input logic rst, input logic [7:0] step,
               output logic [7:0] count, output logic odd);
  always_ff @(posedge clk or posedge rst)
    if (rst) count <= 0; else count <= count + step;
  assign odd = count[0];
  initial $display("counter starts");
  final $display("counter ends at %0d", count);
endmodule
"""

# The refusals of LIB_EXPORT_SPEC 2, each at its position (line:column).
REFUSED = """module refused(input logic a, inout wire b, output logic y);
  int d = 3;
  always @(a) #1 y = a;
  initial #d y = 0;
  assign #2 b = a;
endmodule
"""
REFUSED_LINES = [
    "refused.sv:1:42: error: port 'b' is an inout port; a library's ports are inputs and "
    "outputs of integral types (LIB_EXPORT_SPEC.md 2)",
    "refused.sv:3:15: error: a library cannot have a delay control that is not 0 "
    "(LIB_EXPORT_SPEC.md 2)",
    "refused.sv:4:11: error: a library cannot have a delay control whose value is known only "
    "at run time (LIB_EXPORT_SPEC.md 2)",
    "refused.sv:5:13: error: a library cannot have a delay of a continuous assignment or a "
    "gate that is not 0 (LIB_EXPORT_SPEC.md 2)",
]

HOST = """#include <stdio.h>
#include "counter.h"
static void step(void* m, long long t, int clk, int rst, unsigned s) {
    svLogicVecVal stepv = {s, 0}, count = {0, 0};
    svLogic odd = 0;
    svBitVecVal now = 0, after = 0;
    int r = km_counter_eval(m, t, (svLogic)clk, (svLogic)rst, &stepv, &count, &odd, &now,
                            &after);
    printf("t=%lld state=%d now=%u after=%u count=%u/%u odd=%d\\n", t, r, (unsigned)now,
           (unsigned)after, (unsigned)count.aval, (unsigned)count.bval, odd);
}
int main(void) {
    printf("abi %d\\n", km_counter_abi());
    void* m = km_counter_create("tb.u");
    if (!m) return 1;
    step(m, 0, 0, 1, 3);
    step(m, 5, 0, 0, 3);
    for (int i = 0; i < 3; ++i) {
        step(m, 10 + 10 * i, 1, 0, 3);
        step(m, 15 + 10 * i, 0, 0, 3);
    }
    km_counter_finish(m);
    step(m, 50, 1, 0, 3);
    km_counter_destroy(m);
    return 0;
}
"""
# The flip-flop's outputs go out after NBA at each clock edge and at the
# reset (rule 4), and nothing changes at the falling edges; a call after the
# end runs nothing, returns the state ended (rule 10) and writes the outputs'
# last values, with no change in either group.
HOST_LINES = [
    "abi 1",
    "counter starts",
    "t=0 state=0 now=0 after=3 count=0/0 odd=0",
    "t=5 state=0 now=0 after=0 count=0/0 odd=0",
    "t=10 state=0 now=0 after=3 count=3/0 odd=1",
    "t=15 state=0 now=0 after=0 count=3/0 odd=1",
    "t=20 state=0 now=0 after=3 count=6/0 odd=0",
    "t=25 state=0 now=0 after=0 count=6/0 odd=0",
    "t=30 state=0 now=0 after=3 count=9/0 odd=1",
    "t=35 state=0 now=0 after=0 count=9/0 odd=1",
    "counter ends at 9",
    "t=50 state=4 now=0 after=0 count=9/0 odd=1",
]

# The same calls on a library of --state=2, whose ports are bits: the
# outputs start at 0, so the reset at time 0 changes nothing.
HOST2 = HOST.replace("svLogicVecVal stepv = {s, 0}, count = {0, 0};",
                     "svBitVecVal stepv = s, count = 0;") \
    .replace("svLogic odd = 0;", "svBit odd = 0;") \
    .replace("(svLogic)clk, (svLogic)rst", "(svBit)clk, (svBit)rst") \
    .replace("(unsigned)count.aval, (unsigned)count.bval", "(unsigned)count, 0u")
assert all(text in HOST2 for text in ("svBitVecVal stepv", "svBit odd", "(svBit)rst",
                                      "(unsigned)count, 0u"))
HOST2_LINES = [line.replace("t=0 state=0 now=0 after=3", "t=0 state=0 now=0 after=0")
               for line in HOST_LINES]

failures = []


def run(command, **options):
    """Run a command, and print how long it took: a test that runs into its limit
    says only what it has printed (the nightly of 2026-12-27)."""
    print("+", " ".join(Path(word).name for word in map(str, command[:3])), flush=True)
    start = time.monotonic()
    done = subprocess.run(command, **options)
    print(f"  {time.monotonic() - start:.1f} s", flush=True)
    return done


def check(ok, what):
    if not ok:
        failures.append(what)
        print(f"FAIL: {what}", file=sys.stderr)


def lib_create(kirimasim, args, cwd):
    return run([kirimasim, "lib-create", *args], cwd=cwd, capture_output=True,
               text=True, timeout=600)


def defined_globals(path):
    """The defined global symbols of a library, without the leading _ of macOS."""
    if MAC:
        command = ["nm", "-gU", str(path)]
    elif path.suffix == SHARED:
        command = ["nm", "-D", "--defined-only", str(path)]
    else:
        command = ["nm", "-g", "--defined-only", str(path)]
    out = run(command, capture_output=True, text=True, check=True).stdout
    names = set()
    for line in out.splitlines():
        fields = line.split()
        if len(fields) == 3:
            names.add(fields[2][1:] if MAC and fields[2].startswith("_") else fields[2])
    return names


def products(directory):
    return sorted(p.name for p in Path(directory).iterdir())


def static_link_archive(library, work, tier):
    """The copy of the static library that a host links against.

    A dev build's library carries the debug information of every object of
    kirimasim (133 MB for the counter, 2026-12-07), and a linker that reads it
    passes the 1 GiB limit that tools/mutants.py gives a test, which stops the
    whole nightly. The debug sections change no symbol and no instruction, so
    the host links a copy without them. macOS links the library as it is: it
    has no such limit, and its debug information is smaller.
    """
    objcopy = shutil.which("objcopy")
    if MAC or objcopy is None:
        return library
    stripped = work / f"libcounter-{tier}-stripped.a"
    result = run([objcopy, "--strip-debug", str(library), str(stripped)],
                 capture_output=True, text=True)
    if result.returncode != 0:
        check(False, f"objcopy --strip-debug {library}: {result.stderr}")
        return library
    return stripped


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--kirimasim", required=True)
    parser.add_argument("--cc", required=True)
    parser.add_argument("--cxx", required=True)
    parser.add_argument("--include", required=True, help="the directory of svdpi.h")
    parser.add_argument("--flags", default="", help="the C++ flags of the build")
    args = parser.parse_args()
    # The host takes the build's sanitizers, as the library holds code
    # built with them.
    sanitizers = [f for f in shlex.split(args.flags)
                  if f.startswith(("-fsanitize", "-fno-sanitize"))]
    runtime = [f for f in shlex.split(args.flags) if f.startswith("-stdlib=")]
    with tempfile.TemporaryDirectory() as temp:
        work = Path(temp)
        (work / "counter.sv").write_text(COUNTER)
        (work / "refused.sv").write_text(REFUSED)
        (work / "host.c").write_text(HOST)
        (work / "tops.sv").write_text("module a; endmodule\nmodule b; endmodule\n")

        # The products, and only them, and a C host through the shared and
        # the static library; with --tier=native the libraries hold the
        # generated modules too.
        for tier in ("vm", "native"):
            out = work / f"out_{tier}"
            made = lib_create(args.kirimasim, [f"--tier={tier}", "--top=counter",
                                               f"--out-dir={out.name}", "counter.sv"], work)
            check(made.returncode == 0 and made.stderr == "",
                  f"lib-create --tier={tier} counter: exit {made.returncode}, "
                  f"stderr {made.stderr!r}")
            check(products(out) == sorted(["counter.h", "counter.sv", "libcounter" + SHARED,
                                           "libcounter.a"]),
                  f"--tier={tier} products {products(out)}")
            if made.returncode != 0:
                continue
            entries = {f"km_counter_{e}" for e in ENTRIES}
            for library in ("libcounter" + SHARED, "libcounter.a"):
                names = defined_globals(out / library)
                # A sanitizer's instrumentation defines symbols of its own
                # that its runtime looks for, such as ___asan_globals_registered.
                if sanitizers:
                    names = {n for n in names
                             if not n.lstrip("_").startswith(SANITIZER_SYMBOLS)}
                check(names == entries,
                      f"--tier={tier} {library} shows {sorted(names ^ entries)} beside the entries")

            common = [f"-I{args.include}", f"-I{out}", *sanitizers]
            shared = run(
                [args.cc, "-std=c11", *common, "host.c", f"-L{out}", "-lcounter",
                 f"-Wl,-rpath,{out}", "-o", f"host_shared_{tier}"],
                cwd=work, capture_output=True, text=True)
            check(shared.returncode == 0, f"--tier={tier} host with the shared library: "
                                          f"{shared.stderr}")
            static_archive = static_link_archive(out / "libcounter.a", work, tier)
            static = run(
                [args.cxx, *runtime, *common, "-x", "c", "host.c", "-x", "none",
                 str(static_archive), "-lz", "-lbz2",
                 *([] if MAC else ["-lpthread", "-ldl"]), "-o", f"host_static_{tier}"],
                cwd=work, capture_output=True, text=True)
            check(static.returncode == 0, f"--tier={tier} host with the static library: "
                                          f"{static.stderr}")
            for host in (f"host_shared_{tier}", f"host_static_{tier}"):
                if not (work / host).exists():
                    continue
                ran = run([str(work / host)], cwd=work, capture_output=True,
                          text=True, timeout=120)
                check(ran.returncode == 0 and ran.stdout.splitlines() == HOST_LINES,
                      f"{host}: exit {ran.returncode}\n{ran.stdout}{ran.stderr}")

        # --lib-name names the files and the entries; --state=2 passes bits.
        named = lib_create(args.kirimasim, ["--lib-name=ctr", "--state=2", "--seed=5",
                                            "--out-dir=named", "counter.sv"], work)
        check(named.returncode == 0, f"--lib-name: {named.stderr}")
        if named.returncode == 0:
            check(products(work / "named") == sorted(["ctr.h", "ctr.sv", "libctr" + SHARED,
                                                      "libctr.a"]),
                  f"--lib-name products {products(work / 'named')}")
            # The wrapper is named like the top and calls the library's entries
            # (LIB_EXPORT_SPEC 3); a two-state library's ports are bits.
            wrapper = (work / "named" / "ctr.sv").read_text()
            for text in ("module counter (", "input bit [7:0] step", "output bit odd",
                         "function int km_ctr_eval(", "km_ctr_create($sformatf(\"%m\"))"):
                check(text in wrapper, f"--lib-name wrapper lacks {text!r}")
            header = (work / "named" / "ctr.h").read_text()
            for text in ("int km_ctr_eval(", "svBit i0_clk", "const svBitVecVal* i2_step",
                         "svBitVecVal* o3_count", "svBit* o4_odd"):
                check(text in header, f"--state=2 header lacks {text!r}")

        # --state=2 on both tiers; with --tier=native the library holds the
        # module of approximate two-state values, without the module of known
        # two-state values.
        (work / "host2.c").write_text(HOST2)
        for tier in ("vm", "native"):
            two = work / f"two_{tier}"
            made = lib_create(args.kirimasim, ["--state=2", f"--tier={tier}",
                                               f"--out-dir={two.name}", "counter.sv"], work)
            check(made.returncode == 0 and made.stderr == "",
                  f"--state=2 --tier={tier}: exit {made.returncode}, stderr {made.stderr!r}")
            if made.returncode != 0:
                continue
            built = run(
                [args.cc, "-std=c11", f"-I{args.include}", f"-I{two}", *sanitizers, "host2.c",
                 f"-L{two}", "-lcounter", f"-Wl,-rpath,{two}", "-o", f"host2_{tier}"],
                cwd=work, capture_output=True, text=True)
            check(built.returncode == 0, f"--state=2 --tier={tier} host: {built.stderr}")
            if built.returncode == 0:
                ran = run([str(work / f"host2_{tier}")], cwd=work,
                          capture_output=True, text=True, timeout=120)
                check(ran.returncode == 0 and ran.stdout.splitlines() == HOST2_LINES,
                      f"--state=2 --tier={tier}: exit {ran.returncode}\n{ran.stdout}{ran.stderr}")

        # A design without ports, chosen with --top.
        one = lib_create(args.kirimasim, ["--top=a", "--out-dir=one", "tops.sv"], work)
        check(one.returncode == 0, f"a top without ports: {one.stderr}")

        # Refusals: exit 2, each at its position, and nothing written.
        refused = lib_create(args.kirimasim, ["--out-dir=refused", "refused.sv"], work)
        check(refused.returncode == 2 and refused.stderr.splitlines() == REFUSED_LINES,
              f"refusals: exit {refused.returncode}\n{refused.stderr}")
        check(not (work / "refused").exists() or products(work / "refused") == [],
              "a refused design wrote files")

        # Options and inputs that lib-create does not take.
        for options, message in [
            (["--max-steps=3", "--out-dir=x", "counter.sv"],
             "lib-create does not take --max-steps=3 (CLI.md 1)"),
            (["--tier=auto", "--out-dir=x", "counter.sv"],
             "lib-create does not take --tier=auto (CLI.md 1)"),
            (["+trace", "--out-dir=x", "counter.sv"], "lib-create does not take +trace (CLI.md 1)"),
            (["counter.sv"], "lib-create needs --out-dir=<dir>"),
            (["--out-dir=x", "--out-dir=y", "counter.sv"], "--out-dir needs exactly one directory"),
            (["--out-dir=x"], "lib-create needs at least one file"),
            (["--lib-name=1c", "--out-dir=x", "counter.sv"],
             "--lib-name needs a C identifier, not '1c'"),
            (["--out-dir=x", "tops.sv"],
             "lib-create needs exactly one top module, and the design has 2 (name one with --top)"),
        ]:
            ran = lib_create(args.kirimasim, options, work)
            check(ran.returncode == 2 and f"kirimasim: error: {message}\n" in ran.stderr,
                  f"{options}: exit {ran.returncode}, stderr {ran.stderr!r}")
        check(not (work / "x").exists() or products(work / "x") == [],
              "an option error wrote files")

    if failures:
        print(f"{len(failures)} lib-create checks failed", file=sys.stderr)
        return 1
    print("lib-create checks passed")
    return 0


if __name__ == "__main__":
    sys.exit(main())
