# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""Runs designs with one VPI application of tests/probes/vpi in both tiers, from the source
and from the saved SIR, and compares what the application prints."""
import argparse
import subprocess
import tempfile
from pathlib import Path

from run_vpi_tests import ROOT, build_plugin


def main(title, probe, designs, ordered=True):
    """`designs` has for each name the source and the lines that it prints."""
    parser = argparse.ArgumentParser(description=title)
    parser.add_argument("--kirimasim", type=Path, required=True)
    parser.add_argument("--cc", default="cc")
    args = parser.parse_args()
    exe = str(args.kirimasim.resolve())
    failed, count = [], 0
    with tempfile.TemporaryDirectory(prefix="vpi designs ") as tmp:
        root = Path(tmp)
        plugin = root / f"{probe}.vpi"
        build_plugin(args.cc, ROOT / f"tests/probes/vpi/{probe}.c", plugin)

        def run(*options):
            ran = subprocess.run([exe, f"--vpi={plugin}", *map(str, options)], cwd=root,
                                 capture_output=True, text=True, timeout=120)
            return ran.returncode, ran.stdout.splitlines(), ran.stderr

        for name, (text, wanted) in designs.items():
            source, saved = root / f"{name}.sv", root / f"{name}.sir"
            source.write_text(text)
            code, dump, error = run("--dump-sir=1", source)
            encoded = [row for row in dump if row.startswith("sir 1 ")]
            if code != 0 or len(encoded) != 1:
                failed.append((name, "dump", code, error[-600:]))
                continue
            saved.write_text(encoded[0] + "\n")
            for tier in ("vm", "native"):
                for model in (source, f"--load-sir={saved}"):
                    code, lines, error = run(f"--tier={tier}", model)
                    count += 1
                    if code != 0 or (lines != wanted if ordered else sorted(lines) != sorted(wanted)):
                        failed.append((name, tier, str(model)[-12:], code,
                                       [row for row in lines if row not in wanted][:6],
                                       [row for row in wanted if row not in lines][:6], error[-300:]))
    for row in failed:
        print(row)
    print(f"{probe}: {count} runs, {len(failed)} failed")
    return 1 if failed or not designs else 0
