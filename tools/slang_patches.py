#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

"""Verify the slang patch ledger and optionally replay needed fixes on upstream."""

import argparse
import json
from dataclasses import dataclass
from pathlib import Path
import re
import subprocess

ROOT = Path(__file__).resolve().parents[1]


@dataclass(frozen=True)
class Patch:
    commit: str
    issue: str
    # The tests that fail without the patch, as ctest -R takes them.
    tests: str


def git(source, *args):
    # Without the maintenance that git leaves running after a command: it writes into a
    # temporary repository while the repository is removed.
    return subprocess.check_output(["git", "-c", "maintenance.auto=false", "-C", source, *args],
                                   text=True).strip()


def regression(cell):
    """The tests a ledger row names: the matrix of a generator of the suite,
    [`name`](../../tools/gen_name_matrix.py), or a test of the command line,
    [`cli/name`](../../tests/cli/run_file.py)."""
    for name, file in re.findall(r"\[`([a-z0-9_/]+)`\]\(\.\./\.\./([a-z0-9_/]+\.py)\)", cell):
        if not (ROOT / file).is_file():
            continue
        if file == f"tools/gen_{name}_matrix.py":
            return rf"^suite/[^/]+/{name}_"
        if re.fullmatch(r"cli/[a-z0-9_]+", name) and file.startswith("tests/cli/run_"):
            return f"^{name}$"
    return None


def ledger(path):
    patches = []
    rows = re.search(r"^## [^\n]+\n\n(\|[^\n]+\n)+", path.read_text(), re.M)
    if not rows:
        raise ValueError(f"{path}: missing active patch table")
    for line in rows.group().splitlines():
        columns = [s.strip() for s in line.strip("|").split("|")]
        if not columns[0].isdigit():
            continue
        if len(columns) != 8 or int(columns[0]) != len(patches) + 1:
            raise ValueError(f"{path}: invalid patch row: {line}")
        commit = re.search(r"https://github\.com/kurochan001/slang/commit/([0-9a-f]{40})\)", columns[1])
        issue = re.search(r"(https://github\.com/MikePopoloski/slang/issues/[0-9]+)\)", columns[4])
        # A report the maintainer holds (CLAUDE.md, "Patches to slang"):
        # "Held (<date>)" in English, "保留（<date>）" in Japanese.
        if not issue and re.fullmatch(r"(Held \(|保留（)\d{4}-\d{2}-\d{2}[)）]", columns[4]):
            issue = (None, "held")
        tests = regression(columns[3])
        if not all((commit, issue, tests)):
            raise ValueError(f"{path}: missing commit, upstream issue or regression test: {line}")
        patches.append(Patch(commit[1], issue[1], tests))
    return patches


def names_upstream(line, issue):
    """Whether a fork commit's Upstream line names the ledger's upstream issue.

    The line is "held", the issue's URL, or "slang issue <number>" with an
    optional note in parentheses: a commit pushed to the fork that gives the
    URL may add a cross-reference to the upstream issue, and words do not.
    """
    if line == issue:
        return True
    words = re.fullmatch(r"slang issue ([0-9]+)(?: \([^()]*\))?", line)
    return bool(words) and issue.endswith(f"/issues/{words[1]}")


def verify(source, fetch):
    config = (ROOT / "cmake/Dependencies.cmake").read_text()

    def setting(name):
        match = re.search(rf"^set\(KIRIMASIM_SLANG_{name} ([^)]+)\)$", config, re.M)
        if not match:
            raise ValueError(f"Missing KIRIMASIM_SLANG_{name} in cmake/Dependencies.cmake")
        return match[1]

    base, pin = setting("UPSTREAM_BASE"), setting("PIN")
    patches = ledger(ROOT / "docs/notes/slang-patches.md")
    if patches != ledger(ROOT / "docs/notes/slang-patches.ja.md"):
        raise ValueError("The English and Japanese ledgers disagree")
    owner = "kurochan001" if patches else "MikePopoloski"
    if setting("REPOSITORY") != f"https://github.com/{owner}/slang.git":
        raise ValueError("The configured repository disagrees with the patch ledger")
    if fetch:
        source.mkdir()
        git(source, "init", "-q")
        git(source, "fetch", "--depth", str(len(patches) + 1), "--no-tags", setting("REPOSITORY"), pin)
        git(source, "checkout", "--detach", "FETCH_HEAD")
    parent = base
    for patch in patches:
        if git(source, "show", "-s", "--format=%P", patch.commit) != parent:
            raise ValueError(f"{patch.commit}: history differs from the ledger")
        message = git(source, "show", "-s", "--format=%B", patch.commit)
        lines = re.findall(r"^Upstream: (.+)$", message, re.M)
        if len(lines) != 1 or not names_upstream(lines[0], patch.issue):
            raise ValueError(f"{patch.commit}: Upstream line differs from the ledger")
        parent = patch.commit
    if parent != pin or git(source, "rev-parse", "HEAD") != pin:
        raise ValueError("The configured pin, checkout and final ledger entry must agree")
    return patches


def replay(patches, source, upstream, build):
    if git(upstream, "status", "--porcelain"):
        raise ValueError("Replay needs a clean temporary upstream checkout")
    needed = []
    for patch in patches:
        cmd = ["ctest", "--test-dir", str(build), "-R", patch.tests, "--no-tests=error"]
        listing = subprocess.check_output([*cmd, "--show-only=json-v1"], text=True)
        if not json.loads(listing)["tests"]:
            raise ValueError(f"No tests registered for {patch.tests}")
        result = subprocess.run(cmd, check=False)
        if result.returncode == 0:
            print(f"{patch.commit}: upstream passes {patch.tests}; check for removal", flush=True)
        elif result.returncode == 8:
            needed.append(patch)
        else:
            raise RuntimeError(f"Could not run {patch.tests} on upstream (ctest {result.returncode})")
    if conflicts := apply(needed, source, upstream):
        raise SystemExit(f"{len(conflicts)} patch(es) do not apply to upstream: "
                         + " ".join(patch.commit for patch in conflicts))


def apply(patches, source, upstream):
    """Applies the patches to upstream, and returns those that do not apply.
    Upstream may have changed the same lines: the others still go in, so that
    their tests say whether the rest works."""
    conflicts = []
    for patch in patches:
        git(upstream, "fetch", "--update-shallow", "--no-tags", str(source.resolve()), patch.commit)
        picked = subprocess.run(["git", "-C", upstream, "-c", "user.name=kirimasim CI",
                                 "-c", "user.email=ci@localhost", "cherry-pick", patch.commit],
                                check=False)
        if picked.returncode == 0:
            print(f"Applied {patch.commit} for {patch.issue}", flush=True)
            continue
        print(f"{patch.commit}: does not apply to upstream (tests {patch.tests})", flush=True)
        # A cherry-pick that found nothing to change is stopped by --abort too.
        git(upstream, "cherry-pick", "--abort")
        conflicts.append(patch)
    return conflicts


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source", type=Path, help="clean slang checkout at the configured pin")
    parser.add_argument("--fetch", action="store_true", help="create the pin checkout at a new path")
    parser.add_argument("--replay", type=Path, help="disposable upstream checkout used for the build")
    parser.add_argument("--build", type=Path, help="kirimasim build against that upstream checkout")
    args = parser.parse_args()
    if bool(args.replay) != bool(args.build):
        parser.error("--replay and --build are used together")
    patches = verify(args.source, args.fetch)
    print(f"Verified {len(patches)} slang patch(es)", flush=True)
    if args.replay:
        replay(patches, args.source, args.replay, args.build)


if __name__ == "__main__":
    main()
