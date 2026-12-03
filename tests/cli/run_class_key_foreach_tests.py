#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

"""Class-key foreach on a changing array, in J8 order with the J9 successor rule."""

import argparse
import itertools
from pathlib import Path
import subprocess
import tempfile

# Start with null and the objects numbered 2 and 4. Edit the table while
# visiting object 2. Only keys greater than 2 that are still present follow.
EDITS = {
    "delete_current": ("TABLE.delete(k);", [0, 2, 4]),
    "delete_next": ("TABLE.delete(nodes[4]);", [0, 2]),
    "clear": ("TABLE.delete();", [0, 2]),
    "insert_both_sides": ("TABLE[nodes[1]]=1; TABLE[nodes[3]]=1; TABLE[nodes[5]]=1;", [0, 2, 3, 4, 5]),
    "replace": ("TABLE.delete(); TABLE[nodes[3]]=1; TABLE[nodes[5]]=1;", [0, 2, 3, 5]),
    "reinsert": ("TABLE.delete(k); TABLE[k]=1;", [0, 2, 4]),
    "break": ("TABLE[nodes[3]]=1; break;", [0, 2]),
    "empty": ("", []),
}
# For a multidimensional foreach, use the outer iterator in the body.
PLACES = {
    "module": ("bit a[node];", "a", "a[k]", "a"),
    "property": ("holder h=new;", "h.a", "h.a[k]", "h.a"),
    "fixed_outer": ("bit a[2][node];", "a[1]", "a[i,k]", "a[i]"),
    "assoc_outer": ("bit a[int][node];", "a[7]", "a[i,k]", "a[i]"),
}


def design(place, edit, wait):
    decl, setup, traversal, table = PLACES[place]
    change, expected = EDITS[edit]
    initialize = "" if edit == "empty" else f"{setup}[null]=1; {setup}[nodes[2]]=1; {setup}[nodes[4]]=1;"
    source = f"""class node;
  int id; function new(int n); id=n; endfunction
endclass
class holder; bit a[node]; endclass
module top;
  node nodes[6]; {decl}
  initial begin
    int id;
    foreach (nodes[n]) nodes[n]=new(n);
    {initialize}
    foreach ({traversal}) begin
      if (!{table}.exists(k)) $fatal(1, "missing key");
      id=k==null ? 0 : k.id;
      $display("%0d",id);
      if (id==2) begin
        {"#1;" if wait else ""}
        {change.replace("TABLE", table)}
        continue;
      end
    end
  end
endmodule
"""
    return source, expected


def run(binary, work, args):
    proc = subprocess.run([binary, *args], cwd=work, capture_output=True, text=True, timeout=20)
    if proc.returncode:
        raise ValueError(f"{work.name}: {args}: {proc.stdout}{proc.stderr}")
    return proc.stdout


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("kirimasim", type=Path)
    binary = parser.parse_args().kirimasim.resolve()
    with tempfile.TemporaryDirectory() as tmp:
        for place, edit, wait in itertools.product(PLACES, EDITS, (False, True)):
            work = Path(tmp) / f"{place}_{edit}_{wait}"
            work.mkdir()
            source, expected = design(place, edit, wait)
            (work / "case.sv").write_text(source)
            (work / "case.sir").write_text(run(binary, work, ["--dump-sir=1", "case.sv"]))
            for arg in ("case.sv", "--load-sir=case.sir"):
                got = run(binary, work, [arg]).splitlines()
                if got != [str(key) for key in expected]:
                    raise ValueError(f"{work.name}: {arg}: expected {expected}, got {got}")


if __name__ == "__main__":
    main()
