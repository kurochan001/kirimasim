#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

"""Structure-key order, value preservation and invalid indices (7.8, 12.7.3)."""
import argparse
from pathlib import Path
import subprocess
import tempfile


def cases():
    for width in [5, 65, 129]:
        for signed in [False, True]:
            yield f"packed_{width}_{signed}", f"""
module top;
  typedef struct packed {"signed" if signed else ""} {{ logic [{width-1}:0] v; }} key_t;
  key_t k;
  string a[key_t];
  int n;
  initial begin
    k='0; a[k]="zero";
    k='1; a[k]="ones"; a[k]="updated";
    k='x; a[k]="ignored"; if (a[k]!="") $fatal;
    k='z; a[k]="ignored"; if (a[k]!="") $fatal;
    k=3; if (a[k]!="") $fatal;
    foreach (a[i]) begin
      if (i !== ((n=={0 if signed else 1}) ? key_t'('1) : key_t'('0))) $fatal;
      if (a[i] != ((n=={0 if signed else 1}) ? "updated" : "zero")) $fatal;
      n++;
    end
    if (n!=2) $fatal; $display("ok");
  end
endmodule""", ["index contains X or Z", "nonexistent associative array entry"]
    yield "unpacked", """
module top;
  typedef struct {string a; string b; logic signed [69:0] rank;} key_t;
  task automatic check();
    key_t key,copy;
    logic [88:0] values[key_t];
    int n;
    key.a="ab"; key.b=""; key.rank=0; values[key]=7;
    key.a="a"; key.b="b"; key.rank=0; values[key]=2;
    copy=key; copy.rank=-1; values[copy]=3;
    copy.rank='z; values[copy]=0;
    if (values[copy]!=='x) $fatal;
    foreach (values[i]) begin
      case(n)
        0: if(i.rank!=-1 || values[i]!=3) $fatal;
        1: if(i.a!="a" || i.b!="b" || values[i]!=2) $fatal;
        2: if(i.a!="ab" || i.b!="" || values[i]!=7) $fatal;
      endcase
      n++; if (n==1) continue; if(n==3) break;
    end
    if (n!=3) $fatal;
  endtask
  initial begin check(); check(); $display("ok"); end
endmodule""", ["index contains X or Z"]
    # A ref actual of an entry creates a missing entry first (7.8.7).
    yield "element_ref", """
module top;
  typedef struct packed {bit [7:0] id;} key_t;
  int a[key_t];
  key_t k;
  task automatic bump(ref int x); x = x + 5; endtask
  initial begin
    k = 1; a[k] = 4; bump(a[k]); if (a[k] != 9) $fatal;
    k = 2; bump(a[k]); if (a.num() != 2 || a[k] != 5) $fatal;
    $display("ok");
  end
endmodule""", []
    # An increment or compound assignment makes a missing entry first, with no
    # warning (7.8.7); a whole assignment copies the entries (7.9.9).
    yield "values", """
module top;
  typedef struct packed {bit [7:0] id;} key_t;
  int a[key_t], b[key_t];
  key_t k;
  initial begin
    k = 1; a[k]++; a[k] += 2; b = a; b[k] = 9;
    if (a[k] != 3 || b[k] != 9 || b.num() != 1) $fatal;
    $display("ok");
  end
endmodule""", []
    # A reference to a missing entry of an array that may only be read (a constant
    # or a const ref argument) reads as the entry itself would: it warns unless the
    # array has a default of its own (7.8.6, 7.9.11), and adds nothing.
    for array, value, warnings in [
        ("int m[string]", 0, ["nonexistent associative array entry"]),
        ("int m[string] = '{default: 9}", 9, None),
        ("const int m[string] = '{\"a\": 1}", 0, ["nonexistent associative array entry"]),
        ("const int m[string] = '{\"a\": 1, default: 9}", 9, None),
    ]:
        for place in ["entry", "formal"] if array.startswith("const") else ["formal"]:
            call = "one(m[k])" if place == "entry" else "inner(m, k)"
            yield f"const_ref_{place}_{len(array)}", f"""
module top;
  {array};
  string k = "b";
  int n;
  function automatic int one(const ref int v); return v; endfunction
  function automatic int inner(const ref int a[string], input string i);
    return one(a[i]);
  endfunction
  initial begin
    n = m.num();
    if ({call} != {value} || m.num() != n || m.exists(k)) $fatal;
    $display("ok");
  end
endmodule""", warnings


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--kirimasim", required=True)
    parser.add_argument("--roundtrip", required=True)
    args = parser.parse_args()
    with tempfile.TemporaryDirectory() as tmp:
        for name, source, warnings in cases():
            path = Path(tmp) / f"{name}.sv"
            path.write_text(source)
            proc = subprocess.run(
                [args.kirimasim, str(path)], capture_output=True, text=True, timeout=15
            )
            # None: no warning at all.
            if (proc.returncode or proc.stdout != "ok\n"
                    or (warnings is None and "warning" in proc.stderr)
                    or any(w not in proc.stderr for w in warnings or [])):
                raise SystemExit(f"{name}: {proc.returncode}\n{proc.stdout}{proc.stderr}")
            subprocess.run([args.roundtrip, str(path)], check=True, timeout=15)


if __name__ == "__main__":
    main()
