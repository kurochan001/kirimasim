#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

"""Exercise format-1 save/load at the command line without access to source."""

import argparse
import re
import sys
import tempfile
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parents[1] / "tools"))
import bounded_run  # noqa: E402


def check_bindings(run, work: Path) -> None:
    """SIR_SPEC 1. A reference keeps the caller's slot across a wait.

    Two instances share the spelling of every member. Each task updates
    the other instance. Change the spelling during preprocessing, then
    replay without the source or the public name table.
    """
    design = """module lane(input bit clk);
  int value, delta, sampled;
  always @(posedge clk) sampled <= value + delta;
  task automatic add(ref int dst, input int n);
    #1;
    BODY
  endtask
endmodule
module top;
  bit clk;
  lane l(clk), r(clk);
  initial begin
    l.value = 'h1fa; r.value = 'h2ff;
    l.delta = 10; r.delta = 20;
    r.add(l.value, r.delta);
    l.add(r.value, l.delta);
    clk = 1;
    #1;
    $display("%0d %0d %0d %0d", l.value, r.value, l.sampled, r.sampled);
  end
endmodule
"""
    # Only the low byte wraps. Each clocked process uses its own delta.
    expected = "270 521 280 541\n"
    source = work / "bindings.sv"
    saved = work / "bindings.sir"
    for label, prefix, body in (
            ("plain", "", "dst[7:0] += n;"),
            ("macro", "`define UPDATE(D,V) D[0 +: 8] += V\n", "`UPDATE(dst, n);")):
        source.write_text(prefix + design.replace("BODY", body))
        if run(source.name).stdout != expected:
            raise ValueError(f"{label}: a reference updated the wrong instance or bits")
        sir = run("--dump-sir=1", source.name).stdout
        source.unlink()
        # These are simple paths with no escaped characters. Require an
        # actual table so that a format change cannot disable the check.
        without, count = re.subn(r'names=\[nameEntry\{[^]]+\];', "names=[];", sir)
        if count != 1:
            raise ValueError(f"{label}: could not remove exactly one SIR name table")
        saved.write_text(without)
        for tier in ("vm", "native"):
            if run("--load-sir=" + saved.name, "--tier=" + tier).stdout != expected:
                raise ValueError(f"{label}, {tier}: slot binding changed without names")


def check_property_updates(run, work: Path) -> None:
    """8.29, 10.4.2. Keep the selected instance, merge at delivery."""
    design = """class bank;
  logic [71:0] d[3:2];
  int tag;
  real amount;
endclass
module top;
  bank chosen, original;
  event go;
  bit [3:0] flag;
  int idx = 2, pos = 60, invalid = 4;
  logic [7:0] rhs = 8'h5a;
  initial begin
    chosen = new;
    original = chosen;
    chosen.d[3] = 7;
    chosen.d[2] = 0;
    chosen.d[idx][pos +: 8] <= CONTROL rhs;
    chosen.d[idx][pos +: 4] <= CONTROL 4'hc;
    chosen.d[invalid] <= CONTROL '1;
    {chosen.tag[3:0], flag} <= CONTROL 8'hab;
    chosen.amount <= CONTROL 1.25;
    chosen.d[2] = 72'hf00000000000000009;
    chosen.tag = 'h30;
    chosen = new;
    chosen.d[2] = 4;
    idx = 3; pos = 0; rhs = 0;
    $display("%h %h %h", original.d[2], original.tag, flag);
    #1;
    ->go;
    #1;
    $display("%h %h %h", original.d[2], original.tag, flag);
    ->go;
    #1;
    $display("%h %h %h %h %h %0.2f", original.d[2], original.d[3],
             chosen.d[2], original.tag, flag, original.amount);
  end
endmodule
"""
    # The later nibble replaces the low half of 5a across a word boundary.
    # The f, 9 and 30 are blocking writes made after the captures.
    before = "f00000000000000009 00000030 0\n"
    after = "f5c000000000000009 0000003a b\n"
    final = "f5c000000000000009 000000000000000007 000000000000000004 0000003a b 1.25\n"
    source = work / "property.sv"
    saved = work / "property.sir"
    # The middle display runs in Active at time 2, before a #2 NBA and
    # before the second event. The first event was triggered at time 1.
    for control, middle in (("", after), ("#2", before), ("@(go)", after),
                            ("repeat (2) @(go)", before)):
        source.write_text(design.replace("CONTROL", control))
        expected = before + middle + final
        gc = "--collect=every-safe-point"
        if run(source.name, gc).stdout != expected:
            raise ValueError(f"property NBA {control}: changed receiver, order or bits")
        saved.write_text(run("--dump-sir=1", source.name).stdout)
        source.unlink()
        for tier in ("vm", "native"):
            replay = run("--load-sir=" + saved.name, "--tier=" + tier, gc)
            if replay.stdout != expected:
                raise ValueError(f"property NBA {control}: {tier} replay differs")


def check_row_defaults(run, work: Path) -> None:
    """SIR_SPEC 4.3. A field's row default survives a resize and a saved design."""
    source = work / "row.sv"
    saved = work / "row.sir"
    source.write_text("""module top;
  typedef struct {int row[4:5] = '{3,4};} inner_t;
  typedef struct {inner_t inner = '{'{8,9}}; logic [7:0] a[2] = '{8'hxz,8'h55};} outer_t;
  class holder;
    outer_t d[];
  endclass
  task automatic grow(ref outer_t d[]);
    d = new[1];
    d[0].inner.row[4] = 7;
    #1;
    d = new[2](d);
  endtask
  initial begin
    holder h;
    h = new;
    grow(h.d);
    $display("%0d %0d %0d %h %h", h.d[0].inner.row[4], h.d[1].inner.row[4],
             h.d[1].inner.row[5], h.d[1].a[0], h.d[1].a[1]);
  end
endmodule
""")
    expected = "7 8 9 xz 55\n"
    gc = "--collect=every-safe-point"
    if run(source.name, gc).stdout != expected:
        raise ValueError("a class field lost its declared row default")
    saved.write_text(run("--dump-sir=1", source.name).stdout)
    source.unlink()
    for tier in ("vm", "native"):
        if run("--load-sir=" + saved.name, "--tier=" + tier, gc).stdout != expected:
            raise ValueError(f"{tier} replay lost a declared row default")


def check(exe: str, work: Path) -> None:
    def run(*args: str, code: int = 0, diagnostic: str = ""):
        proc = bounded_run.run([exe, *args], cwd=work, timeout=30)
        if proc.returncode != code or diagnostic not in proc.stderr:
            raise ValueError(f"{args}: exit {proc.returncode}, stderr: {proc.stderr}")
        if code and proc.stdout:
            raise ValueError(f"{args}: unexpected stdout on error: {proc.stdout}")
        return proc

    source = work / "source.sv"
    source.write_text("""module top;
  logic q;
  initial begin
    $dumpvars(0, top);
    if (q) $display("taken");
    $display("q=%b arg=%d", q, $test$plusargs("flag"));
    #3 q=1;
    $display("done");
  end
endmodule
""")
    legacy = run("--dump-sir", source.name).stdout
    if run("--dump-sir=0", source.name).stdout != legacy:
        raise ValueError("explicit format 0 differs from the default")
    opts = ["--init-values=one", "--cond-x=warn"]
    saved = work / "saved.sir"
    load = "--load-sir=" + saved.name
    plain = run("--dump-sir=1", source.name).stdout
    marked = run("--dump-sir=1", *opts, source.name).stdout
    direct = run(*opts, "--stats=json", "--wave=trace.vcd", source.name, "+flag")
    wave = work / "trace.vcd"

    def trace() -> str:
        return re.sub(r"\$date\s+.*?\$end", "", wave.read_text(), count=1, flags=re.S)

    direct_wave = trace()
    wave.unlink()
    source.unlink()
    saved.write_text("// canonicalize this input\n" + marked)
    if run(load, "--dump-sir=1").stdout != marked:
        raise ValueError("format-1 canonical bytes changed on readback")
    replay = run(load, *opts, "--stats=json", "--wave=trace.vcd", "+flag")
    if (replay.stdout != direct.stdout or "q=1" not in replay.stdout or
            "done" not in replay.stdout or trace() != direct_wave):
        raise ValueError("saved design changed output, counters or VCD")
    saved.write_text(plain)
    if run(load, "--dump-sir=0").stdout != legacy:
        raise ValueError("legacy inspection differs after format-1 readback")
    run(load, "--cond-x=warn", code=2, diagnostic="instrumentation for --cond-x")
    run(load, "--init-values=one", code=2, diagnostic="instrumentation for --init-values")
    for args in ([load, "other.sv"], [load, "--top=top"], ["parse", load], [load, load],
                 ["--load-sir="], [load, "--dump-sir=2"], [load, "--dump-sir=1", "--stats=json"]):
        run(*args, code=2, diagnostic="kirimasim: error:")
    for text, error in (("sir 2 design{}", "header"), ("sir 1 design{}", "missing record field"),
                        (plain + "trailing", "unexpected text after design"),
                        (legacy, "header")):
        saved.write_text(text)
        run(load, code=2, diagnostic=error)
    with saved.open("wb") as f:
        f.truncate((256 << 20) + 1)  # One byte past the input limit in CLI.md 2.3.
    run(load, code=2, diagnostic="size limit exceeded")
    saved.unlink()
    run(load, code=2, diagnostic="cannot open SIR file")
    check_bindings(run, work)
    check_property_updates(run, work)
    check_row_defaults(run, work)


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--kirimasim", required=True, type=Path)
    args = parser.parse_args()
    try:
        with tempfile.TemporaryDirectory() as tmp:
            check(str(args.kirimasim.resolve()), Path(tmp))
    except (OSError, ValueError, bounded_run.OutputLimit) as error:
        print(error, file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
