#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

"""tools/check_compatibility.py on this repository and on copies with one value
changed: a pin that moves in its own file, a row that keeps an old value, a
tag that differs, two sv-tests fetches that disagree, and the page of each
language."""

import re
import shutil
import sys
import tempfile
from pathlib import Path

REPO = Path(__file__).resolve().parent.parent.parent
sys.path.insert(0, str(REPO / "tools"))
import check_compatibility as tool  # noqa: E402

FILES = [tool.DEPENDENCIES, tool.POPULATION, tool.NIGHTLY, *tool.PAGES]
failures = []


def check(ok, what):
    if not ok:
        failures.append(what)
        print(f"FAIL: {what}", file=sys.stderr)


def copy_tree(root):
    for name in FILES:
        target = root / name
        target.parent.mkdir(parents=True, exist_ok=True)
        shutil.copyfile(REPO / name, target)


def bump(text, old, at=-1):
    """`text` with one character of the first `old` replaced by a digit."""
    index = text.index(old) + (at if at >= 0 else len(old) + at)
    return text[:index] + ("0" if text[index] != "0" else "1") + text[index + 1:]


def changed(name, old, at=-1):
    with tempfile.TemporaryDirectory() as temp:
        root = Path(temp)
        copy_tree(root)
        path = root / name
        text = path.read_text(encoding="utf-8")
        path.write_text(bump(text, old, at), encoding="utf-8")
        return tool.check(root)


def page_value(page, row):
    return tool.named_values(tool.table_row(tool.read(REPO, page), row))[0]


def page_tag(page):
    return re.search(r"kirimasim-[0-9a-f]{8}-[0-9]+", tool.read(REPO, page)).group(0)


def main():
    dependencies = tool.read(REPO, tool.DEPENDENCIES)
    pin = re.search(r"set\(KIRIMASIM_SLANG_PIN ([0-9a-f]{40})\)", dependencies).group(1)
    tag = re.search(r"#\s*(kirimasim-[0-9a-f]{8}-[0-9]+)", dependencies).group(1)
    population = re.search(r"kirimasim-tests ([0-9a-f]{6,40})",
                           tool.read(REPO, tool.POPULATION)).group(1)
    sv = tool.sv_tests_commits(tool.read(REPO, tool.NIGHTLY))[0]

    with tempfile.TemporaryDirectory() as temp:
        root = Path(temp)
        copy_tree(root)
        check(tool.check(root) == [], "a copy of the repository agrees")

    cases = [
        # The page names the pin's leading digits, so a change beyond them is
        # invisible to it by design; the first digit moves the prefix.
        ("the pin moves in Dependencies.cmake", tool.DEPENDENCIES, pin, 0),
        ("the tag moves in Dependencies.cmake", tool.DEPENDENCIES, tag),
        ("the population moves in p1_population.txt", tool.POPULATION, population),
        ("one sv-tests fetch moves in nightly.yml", tool.NIGHTLY, sv),
        ("the English slang row keeps an old pin", tool.PAGES[0],
         page_value(tool.PAGES[0], "slang")),
        ("the English slang row keeps an old tag", tool.PAGES[0], page_tag(tool.PAGES[0])),
        ("the Japanese kirimasim-tests row keeps an old population", tool.PAGES[1],
         page_value(tool.PAGES[1], "kirimasim-tests")),
        ("the Japanese sv-tests row keeps an old commit", tool.PAGES[1],
         page_value(tool.PAGES[1], "sv-tests")),
    ]
    for what, name, old, *at in cases:
        check(bool(changed(name, old, *at)), f"{what} is reported")

    for failure in failures:
        print(f"check_compatibility test: {failure}", file=sys.stderr)
    if failures:
        return 1
    print(f"check_compatibility test: {len(cases) + 1} case(s) passed")
    return 0


if __name__ == "__main__":
    sys.exit(main())
