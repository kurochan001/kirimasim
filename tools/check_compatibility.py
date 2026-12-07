#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

"""Checks the first table of COMPATIBILITY.md against the files that set it.

  tools/check_compatibility.py              # exit 1 if a row disagrees
  tools/check_compatibility.py --root DIR   # check another tree

The first table repeats three pins that are set elsewhere: the slang pin with
its upstream base and the fork's tag (cmake/Dependencies.cmake), the
kirimasim-tests population (tests/gates/p1_population.txt) and the sv-tests
commit (.github/workflows/nightly.yml). A pin update that forgets the page
leaves it wrong, and nothing else notices. The check reads local files only
and needs no network, so the lint job and tools/local_ci.py run it.
"""

import argparse
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
PAGES = ("docs/COMPATIBILITY.md", "docs/COMPATIBILITY.ja.md")
NIGHTLY = ".github/workflows/nightly.yml"
POPULATION = "tests/gates/p1_population.txt"
DEPENDENCIES = "cmake/Dependencies.cmake"


def read(root: Path, name: str) -> str:
    return (root / name).read_text(encoding="utf-8")


def table_row(page: str, row: str) -> str | None:
    """The first table's line whose first cell starts with `row`, or None."""
    for line in page.split("\n"):
        if not line.startswith("|"):
            continue
        cells = [cell.strip() for cell in line.strip().strip("|").split("|")]
        if cells and cells[0].startswith(row):
            return line
    return None


def named_values(line: str) -> list[str]:
    """The backticked hexadecimal values of a row, as long as a leading prefix."""
    return re.findall(r"`([0-9a-f]{6,40})`", line)


def check_row(page_name: str, page: str, row: str, values: list[str],
              problems: list[str]) -> str | None:
    """Checks one row against the values it has to name; returns the row's line."""
    line = table_row(page, row)
    if line is None:
        problems.append(f"{page_name}: no row for {row}")
        return None
    found = named_values(line)
    for token in found:
        # A page that keeps an old value must fail even beside the new one.
        if len(token) >= 8 and not any(value.startswith(token) for value in values):
            problems.append(f"{page_name}: the {row} row names `{token}`, "
                            f"which is not a prefix of any pin")
    for value in values:
        if not any(len(token) >= 8 and value.startswith(token) for token in found):
            problems.append(f"{page_name}: the {row} row does not name the leading digits "
                            f"of {value}")
    return line


def sv_tests_commits(nightly: str) -> list[str]:
    return re.findall(r"chipsalliance/sv-tests\.git\s*\\\s*\n\s*([0-9a-f]{40})", nightly)


def check(root: Path) -> list[str]:
    """The disagreements between the page and the files that set the pins."""
    problems: list[str] = []
    try:
        dependencies = read(root, DEPENDENCIES)
        population_file = read(root, POPULATION)
        nightly = read(root, NIGHTLY)
    except OSError as error:
        return [str(error)]

    pin = re.search(r"set\(KIRIMASIM_SLANG_PIN ([0-9a-f]{40})\)", dependencies)
    base = re.search(r"set\(KIRIMASIM_SLANG_UPSTREAM_BASE ([0-9a-f]{40})\)", dependencies)
    tag = re.search(r"GIT_TAG\s+\$\{KIRIMASIM_SLANG_PIN\}\s*#\s*"
                    r"(kirimasim-[0-9a-f]{8}-[0-9]+)", dependencies)
    if pin is None:
        problems.append(f"{DEPENDENCIES}: no KIRIMASIM_SLANG_PIN")
    if base is None:
        problems.append(f"{DEPENDENCIES}: no KIRIMASIM_SLANG_UPSTREAM_BASE")
    if tag is not None and base is not None:
        parts = tag.group(1).split("-")
        if parts[1] != base.group(1)[:8]:
            problems.append(f"{DEPENDENCIES}: the tag {tag.group(1)} does not name "
                            f"the upstream base {base.group(1)[:8]}")

    population = re.search(r"kirimasim-tests ([0-9a-f]{6,40})",
                           population_file.split("\n", 1)[0])
    if population is None:
        problems.append(f"{POPULATION}: the first line names no kirimasim-tests commit")

    commits = sv_tests_commits(nightly)
    if not commits:
        problems.append(f"{NIGHTLY}: no fetch of chipsalliance/sv-tests names a commit")
    elif len(set(commits)) != 1:
        problems.append(f"{NIGHTLY}: the sv-tests fetches name "
                        + ", ".join(sorted(set(commits))))

    if pin is None or base is None or population is None or not commits:
        return problems

    slang = [pin.group(1), base.group(1)]
    pop = [population.group(1)]
    sv = [commits[0]]
    for page in PAGES:
        try:
            text = read(root, page)
        except OSError as error:
            problems.append(str(error))
            continue
        line = check_row(page, text, "slang", slang, problems)
        if line is not None and tag is not None and tag.group(1) not in line:
            problems.append(f"{page}: the slang row does not name the tag {tag.group(1)}")
        check_row(page, text, "kirimasim-tests", pop, problems)
        check_row(page, text, "sv-tests", sv, problems)
    return problems


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--root", type=Path, default=ROOT)
    args = ap.parse_args()
    problems = check(args.root.resolve())
    for problem in problems:
        print(f"check_compatibility: {problem}", file=sys.stderr)
    if problems:
        return 1
    print(f"check_compatibility: {len(PAGES)} pages agree with the files that set the pins")
    return 0


if __name__ == "__main__":
    sys.exit(main())
