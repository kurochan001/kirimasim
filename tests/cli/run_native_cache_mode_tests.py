#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

"""A freshly compiled native module remains usable under the caller's file-creation mask."""

import os
import subprocess
import sys
import tempfile
from pathlib import Path


def main():
    binary = Path(sys.argv[1]).resolve()
    with tempfile.TemporaryDirectory() as tmp:
        work = Path(tmp)
        source = work / "design.sv"
        source.write_text("module top; bit a; wire y = !a;"
                          ' initial begin #1; a=1; #1; $display("y=%0d",y); end endmodule\n')
        for mask in (0o002, 0o022, 0o077):
            for default in (False, True):
                parent = work / f"{mask:o}-{default}" / "nested"
                cache = parent / "kirimasim"
                env = dict(os.environ, XDG_CACHE_HOME=str(parent))
                # The explicit path also covers a missing parent and a trailing slash.
                flags = [] if default else [f"--cache-dir={cache}/"]
                command = [binary, "--tier=native", *flags, source]
                stamps = None
                for _ in range(2):
                    result = subprocess.run(command, cwd=work, env=env, umask=mask,
                                            capture_output=True, text=True, timeout=40)
                    if result.returncode or result.stdout.strip() != "y=0":
                        raise AssertionError((mask, default, result.stdout, result.stderr))
                    modules = {f: f.stat().st_mtime_ns for f in cache.glob("native-v1/*/model.so")}
                    assert modules, (mask, default, "missing native module")
                    for path in (cache, cache / "native-v1", *modules):
                        assert path.stat().st_mode & 0o022 == 0, path
                    if stamps is not None:
                        assert modules == stamps, (mask, default, "cache hit rebuilt a module")
                    stamps = modules


if __name__ == "__main__":
    main()
