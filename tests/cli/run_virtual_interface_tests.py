#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""IEEE 1800-2023 25.9, scalar virtual interface identity and member access."""
import argparse
from pathlib import Path
import subprocess
import sys
import tempfile

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "tools"))
import bounded_run  # noqa: E402


def select_design(width, ascending):
    """10.4.2, 11.5.1, 25.9. Change every input while an update is pending."""
    bounds = f"0:{width-1}" if ascending else f"{width-1}:0"
    lines = [f"interface wires; logic [{bounds}] a, b; endinterface",
             "module top; wires x(), y(); virtual wires v; int k; logic [7:0] payload;",
             "initial begin"]
    cases = 0
    for receiver in ("x", "v"):
        for low in (2, width-4):
            left, right = ((width-4-low, width-1-low) if ascending else (low+3, low))
            for sel, index in [(f"{left}:{right}", 0), ("k +: 4", min(left, right)),
                               ("k -: 4", max(left, right))]:
                for delay in ("", "#2"):
                    for concat in (True, False):
                        cases += 1
                        target = f"{receiver}.a[{sel}]"
                        value = "payload[7:4]"
                        if concat:
                            last = f"{width-4}:{width-1}" if ascending else "3:0"
                            target, value = f"{{{target}, {receiver}.b[{last}]}}", "payload"
                        changes = "#1; if (x.a !== 1 || x.b !== 32) $fatal;" if delay else ""
                        lines += [f"v=x; x.a=1; x.b=32; y.a=5; y.b=8; k={index}; payload=8'hd6;",
                                  f"{target} <= {delay} {value};",
                                  f"v=y; k=1; payload=0; {changes} #2;",
                                  f"if (x.a !== {width}'h{(13 << low) | 1:x} || "
                                  f"x.b !== {38 if concat else 32} || y.a !== 5 || y.b !== 8) "
                                  f'$fatal(1, "capture {cases}");']
    return "\n".join(lines + ['$display("ok");', "end endmodule", ""]), cases


def check_selects(binary, root):
    total = 0
    for width in (8, 65, 129):
        for ascending in (False, True):
            path = root / "select.sv"
            source, count = select_design(width, ascending)
            path.write_text(source)
            for flags in (["--tier=vm", path.name], ["--tier=native", path.name],
                          ["--dump-sir=1", path.name], ["--load-sir=select.sir"]):
                run = bounded_run.run([binary, *flags], cwd=root, timeout=60)
                if run.returncode or ": error:" in run.stderr:
                    raise SystemExit(f"{width} {ascending} {flags}: {run.stderr}")
                if flags[0] == "--dump-sir=1":
                    (root / "select.sir").write_text(run.stdout)
                    path.unlink()
                else:
                    if run.stdout != "ok\n":
                        raise SystemExit(f"{width} {ascending} {flags}: {run.stdout}")
                    total += count
    print(total, "indexed and fixed selections matched")


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--kirimasim", required=True)
    parser.add_argument("--roundtrip", required=True)
    args = parser.parse_args()
    with tempfile.TemporaryDirectory() as tmp:
        check_selects(str(Path(args.kirimasim).resolve()), Path(tmp))
        for width in [1, 17, 129]:
            bits = f"logic [{width-1}:0]"
            prefix = f"interface link #(parameter W={width}); logic [W-1:0] d; endinterface\n"
            for name, body, rc, message in [
                ("copy", f"""module top; link a(), b(); link #(3) different();
                  virtual link v; int events;
                  always @(b.d) events++;
                  task automatic check(virtual link x);
                    virtual link prev; prev=x;
                    x=a; x.d='0; prev.d='1;
                    if (prev==x || prev!=v || prev.d!=='1 || x.d!=='0) $fatal;
                  endtask
                  initial begin if (v!=null) $fatal; v=b; check(v); #1;
                    if (v.d!=='1 || events!=1) $fatal; v=null;
                    if (v!=null) $fatal; $display("ok"); end endmodule""", 0, ""),
                ("null", f"""module top; link a(); virtual link v;
                  initial begin {bits} tmp; tmp=v.d; $display("unreachable"); end endmodule""",
                 1, "null virtual interface"),
                # Updates through a handle and handles in class properties
                # (P5.4 slice 1; SIR_SPEC 3.2.3).
                ("nba", """module top; link a(); virtual link v;
                  initial begin v=a; v.d<='1; #1 if (a.d!=='1) $fatal;
                    $display("ok"); end endmodule""", 0, ""),
                ("property", """module top; link a(); class holder; virtual link v; endclass
                  holder h; initial begin h=new; h.v=a; h.v.d='1; if (a.d!=='1) $fatal;
                    $display("ok"); end endmodule""", 0, ""),
                ("delayed_target", """module top; link a(); virtual link v;
                  initial begin v=a; v.d = #1 '1; if ($time!=1 || a.d!=='1) $fatal;
                    $display("ok"); end endmodule""", 0, ""),
                ("delayed_concat", """module top; link a(); virtual link v; bit b;
                  initial begin v=a; a.d='0; {b, v.d[0]} = #1 3;
                    if (b!==1 || a.d[0]!==1) $fatal; $display("ok"); end endmodule""", 0, ""),
                ("delayed_read", f"""module top; link a(); virtual link v; {bits} result;
                  initial begin v=a; #1 v.d='1; result = #1 v.d;
                    if(result!=='1) $fatal; $display("ok"); end endmodule""", 0, ""),
            ]:
                path = Path(tmp) / f"{name}.sv"
                path.write_text(prefix + body)
                proc = subprocess.run(
                    [args.kirimasim, str(path)], capture_output=True, text=True, timeout=15
                )
                if (proc.returncode != rc or (rc == 0 and proc.stdout != "ok\n")
                        or message not in proc.stderr + proc.stdout):
                    raise SystemExit(f"{width} {name}: {proc.returncode}\n{proc.stdout}{proc.stderr}")
                if rc != 2:
                    subprocess.run([args.roundtrip, str(path)], check=True, timeout=15)

if __name__ == "__main__":
    main()
