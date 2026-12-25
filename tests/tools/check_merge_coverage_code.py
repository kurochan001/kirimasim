#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""tools/merge_coverage.py on the code section of every version that
ASSERTION_COVERAGE_SPEC gives: code-1 (line, branch), code-2 (toggle
selected), code-3 (expression selected), code-4 (fsm selected) and code-5
(assertion selected), whose merge rules are those of "Code points in the coverage file". Every selection of kinds, with
every arm and reason its kinds have, merges by adding counts with
saturation; a version that is not the one of its kinds, kinds out of
order, an arm or a reason that the row's kind does not have, and inputs
of different selections are rejected. kirimasim writes no expression
rows yet (CLI.md 2.10), so these files are made here from the rules of
"Expression points"; tests/cli/run_toggle_coverage_tests.py merges files
that kirimasim writes."""

from copy import deepcopy
from itertools import combinations
import json
from pathlib import Path
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools"))
import merge_coverage  # noqa: E402

KINDS = ("line", "branch", "toggle", "expression", "fsm", "assertion")
U64 = (1 << 64) - 1


def measured(kind, line, arms, instance="top"):
    return [dict(kind=kind, instance=instance, source=[0, line, 5], ordinal=k, arm=arm, count=k + 1)
            for k, arm in enumerate(arms)]


def unmeasured(kind, rows):
    """Rows (line, arm, reason[, ordinal]); the ordinal is 0 by default."""
    return [dict(kind=kind, instance="" if row[2] == "no-instance" else "top",
                 source=[0, row[0], 5], ordinal=row[3] if len(row) > 3 else 0, arm=row[1],
                 reason=row[2])
            for row in rows]


OUTCOMES = ("true", "false", "true-masked", "false-masked", "unknown", "skipped")
# The rows of each kind, with each arm and reason that the kind has.
ROWS = {
    "line": (measured("line", 3, [""]),
             unmeasured("line", [(2, "", "initializer"), (4, "", "continuous"),
                                 (20, "", "no-instance")])),
    "branch": (measured("branch", 5, ["true", "false"]) + measured("branch", 6, ["0", "12", "default"]),
               unmeasured("branch", [(7, "", "loop"), (8, "true", "constant-folded"),
                                     (21, "", "no-instance"), (22, "true", "no-instance")])),
    "toggle": (measured("toggle", 9, ["rise@0", "fall@0", "rise@1", "fall@1"])
               + measured("toggle", 10, ["rise@0", "fall@0"]),
               unmeasured("toggle", [(11, "", "automatic"), (12, "", "unpacked"),
                                     (13, "", "non-integral"), (14, "", "no-storage"),
                                     (23, "", "no-instance")])),
    # Terms 0 and 10 of one expression are measured; the row of its constant
    # term 2 has the expression's position and an ordinal of its own.
    "expression": (measured("expression", 15, [f"{o}@{t}" for t in (0, 10) for o in OUTCOMES]),
                   unmeasured("expression", [(15, "2", "constant", 12), (16, "", "constant-folded"),
                                             (17, "", "timing-control"), (24, "", "no-instance")])),
    "fsm": (measured("fsm", 18, ["state@0", "state@7", "state@other", "state@unknown", "arc@0-7",
                                 "arc@7-0", "arc@other"]),
            unmeasured("fsm", [(19, "", "array"), (25, "", "one-value"),
                               (31, "", "no-state")])),
    "assertion": (measured("assertion", 26, ["attempt", "success", "vacuous", "failure", "disabled",
                                             "killed"]),
                  unmeasured("assertion", [(27, "", "no-instance")])),
}
# Arms and reasons each kind does not have: (measured arm, or the
# unmeasured row's arm and reason).
WRONG = {
    "line": [("x", None), ("", "loop"), ("", "unpacked")],
    "branch": [("maybe", None), ("01", None), ("rise@0", None), ("", "initializer")],
    "toggle": [("", None), ("rise@01", None), ("up@0", None), ("rise0", None), ("true@0", None),
               ("rise@0", "unpacked"), ("", "loop"), ("", "constant")],
    "expression": [("", None), ("true", None), ("true@", None), ("masked@0", None),
                   ("true@01", None), ("rise@0", None), ("", "constant"), ("0", "constant-folded"),
                   ("0", "timing-control"), ("", "initializer"), ("", "automatic")],
    "fsm": [("", None), ("state@07", None), ("arc@1-1", None), ("rise@0", None),
            ("state@0", "array"), ("", "no-instance"), ("", "loop")],
    "assertion": [("", None), ("true", None), ("attempts", None), ("state@0", None),
                  ("attempt", "no-instance"), ("", "loop"), ("", "constant")],
}


def version(kinds):
    if "assertion" in kinds:
        return "code-5"
    if "fsm" in kinds:
        return "code-4"
    return "code-3" if "expression" in kinds else "code-2" if "toggle" in kinds else "code-1"


def document(kinds):
    code = dict(definitions=version(kinds), kinds=list(kinds), scopes=["top"], points=[],
                unmeasured=[])
    for kind in kinds:
        code["points"] += deepcopy(ROWS[kind][0])
        code["unmeasured"] += deepcopy(ROWS[kind][1])
    return dict(schema="kirimasim.coverage/1", definitions="functional-1", design="0" * 64,
                instances=[], points=[], unmeasured=[], directives=[], code=code)


def merged(work, *docs):
    """The code section of the merge, or None when it is rejected."""
    paths = []
    for k, doc in enumerate(docs):
        paths.append(work / f"in{k}.json")
        paths[-1].write_text(json.dumps(doc), encoding="utf-8")
    try:
        return merge_coverage.merge(paths)["code"]
    except ValueError:
        return None


def main():
    failures = []

    def expect(condition, what):
        if not condition:
            failures.append(what)

    selections = [c for n in range(1, len(KINDS) + 1) for c in combinations(KINDS, n)]
    with tempfile.TemporaryDirectory() as directory:
        work = Path(directory)
        for kinds in selections:
            name = ",".join(kinds)
            doc = document(kinds)
            total = merged(work, doc, doc)
            want = deepcopy(doc["code"])
            for row in want["points"]:
                row["count"] *= 2
            expect(total == want, f"{name}: two inputs do not add")
            full = deepcopy(doc)
            for row in full["code"]["points"]:
                row["count"] = U64
            total = merged(work, full, doc)
            expect(total is not None and all(r["count"] == U64 for r in total["points"]),
                   f"{name}: counts do not saturate")
            for other in {"code-1", "code-2", "code-3", "code-4", "code-5"} - {version(kinds)}:
                bad = deepcopy(doc)
                bad["code"]["definitions"] = other
                expect(merged(work, bad, bad) is None, f"{name}: accepted as {other}")
            if len(kinds) > 1:
                bad = deepcopy(doc)
                bad["code"]["kinds"].reverse()
                expect(merged(work, bad, bad) is None, f"{name}: accepted kinds out of order")
            for other in selections:
                if other != kinds:
                    expect(merged(work, doc, document(other)) is None,
                           f"{name}: merged with {','.join(other)}")
        for kind, wrong in WRONG.items():
            for arm, reason in wrong:
                bad = document((kind,))
                row = bad["code"]["points" if reason is None else "unmeasured"][0]
                row["arm"] = arm
                if reason is not None:
                    row["reason"] = reason
                expect(merged(work, bad, bad) is None,
                       f"{kind}: accepted arm {arm!r}" + (f" with reason {reason}" if reason else ""))
        # The command: a toggle and an expression file merge; a wrong
        # version is an input error (exit code 2).
        for kinds in (("toggle",), ("line", "branch", "toggle", "expression")):
            doc = document(kinds)
            (work / "a.json").write_text(json.dumps(doc), encoding="utf-8")
            proc = subprocess.run([sys.executable, ROOT / "tools" / "merge_coverage.py", "-o",
                                   "sum.json", "a.json", "a.json"], cwd=work, capture_output=True,
                                  text=True)
            expect(proc.returncode == 0 and json.loads(
                (work / "sum.json").read_text(encoding="utf-8"))["code"]["definitions"]
                == version(kinds), f"command on {','.join(kinds)}: {proc.stderr}")
            doc["code"]["definitions"] = "code-1"
            (work / "a.json").write_text(json.dumps(doc), encoding="utf-8")
            proc = subprocess.run([sys.executable, ROOT / "tools" / "merge_coverage.py", "-o",
                                   "sum.json", "a.json", "a.json"], cwd=work, capture_output=True,
                                  text=True)
            expect(proc.returncode == 2 and "incompatible code coverage definitions" in proc.stderr,
                   f"command on {','.join(kinds)} as code-1: {proc.returncode} {proc.stderr}")
    for failure in failures:
        print(f"merge_coverage_code: {failure}", file=sys.stderr)
    print(f"merge_coverage_code: {len(selections)} selections, {len(failures)} failures")
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
