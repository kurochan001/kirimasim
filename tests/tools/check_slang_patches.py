#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

"""Checks the ledger of the slang patches without a slang checkout: both
languages list the same patches, the last one is the configured pin, and each
names a registered test. CI also compares it with the history of the pin."""

from pathlib import Path
import re
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[2]
sys.dont_write_bytecode = True
sys.path.insert(0, str(ROOT / "tools"))

import slang_patches


def main():
    english = ROOT / "docs/notes/slang-patches.md"
    patches = slang_patches.ledger(english)
    assert patches == slang_patches.ledger(ROOT / "docs/notes/slang-patches.ja.md")
    config = (ROOT / "cmake/Dependencies.cmake").read_text()
    pin = re.search(r"^set\(KIRIMASIM_SLANG_PIN ([0-9a-f]{40})\)$", config, re.M)[1]
    assert not patches or patches[-1].commit == pin, (patches[-1].commit, pin)
    commands = (ROOT / "tests/cli/CMakeLists.txt").read_text()
    for patch in patches:
        if patch.tests.startswith("^cli/"):
            assert f"add_test(NAME {patch.tests[1:-1]}\n" in commands, patch.tests

    # A row needs a test that exists.
    row = re.search(r"^\| 1 \|.*$", english.read_text(), re.M)[0]
    columns = row.split(" | ")
    link = columns[3]
    for test, tests in (
            (link, patches[0].tests),
            ("[`cli/interconnect_nets`](../../tests/cli/run_interconnect_tests.py)",
             "^cli/interconnect_nets$"),
            ("[#1](https://github.com/kurochan001/kirimasim/issues/1)", None),
            ("[`cli/interconnect_nets`](../../tests/cli/run_no_such_tests.py)", None),
            ("[`no_such`](../../tools/gen_no_such_matrix.py)", None),
            ("[`tagged_union`](../../tools/gen_clock_name_matrix.py)", None)):
        columns[3] = test
        with tempfile.TemporaryDirectory() as root:
            path = Path(root) / "ledger.md"
            path.write_text("## Active\n\n" + " | ".join(columns) + "\n")
            try:
                got = slang_patches.ledger(path)[0].tests
            except ValueError as error:
                assert "regression test" in str(error), error
                got = None
        assert got == tests, (test, got)
    print(f"{len(patches)} patches")


if __name__ == "__main__":
    main()
