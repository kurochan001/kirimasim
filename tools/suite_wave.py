# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""Normalize kirimasim's VCD output for external :wave_expected: checks."""

from pathlib import Path
import re


def waveform(path: Path) -> list[str]:
    """Compare visible changes, including every name that shares a VCD code."""
    scope = []
    scopes = set()
    signals = {}
    timescale = ""
    changes = []
    previous = {}
    pending = {}
    tick = 0

    def flush():
        changed = [f"{name}={value}" for name, value in sorted(pending.items())
                   if previous.get(name) != value]
        if changed:
            changes.append(f"t={tick} " + " ".join(changed))
        previous.update(pending)
        pending.clear()

    with path.open(encoding="utf-8") as stream:
        for raw in stream:
            line = raw.strip()
            if not line:
                continue
            if line.startswith("$"):
                if line in ("$dumpvars", "$dumpall", "$dumpon", "$dumpoff", "$end"):
                    continue
                while not line.endswith("$end"):
                    extra = next(stream, None)
                    if extra is None:
                        raise ValueError("unterminated VCD directive")
                    line += " " + extra.strip()
                parts = line.split()
                if parts[0] == "$timescale":
                    timescale = "".join(parts[1:-1])
                elif parts[0] == "$scope" and len(parts) == 4:
                    scope.append(parts[2].removeprefix("\\"))
                elif parts[0] == "$upscope" and scope:
                    scope.pop()
                elif parts[0] == "$var" and len(parts) >= 6:
                    kind, width, code, name = parts[1:5]
                    signals.setdefault(code, [])
                    if kind != "parameter":
                        full = ".".join([*scope, name.removeprefix("\\")])
                        scopes.update(".".join(scope[:n]) for n in range(1, len(scope) + 1))
                        signals[code].append((full, kind, int(width)))
                elif parts[0] not in ("$comment", "$date", "$version", "$enddefinitions"):
                    raise ValueError(f"invalid VCD directive: {line}")
                continue
            if line.startswith("#"):
                when = int(line[1:])
                if when < tick:
                    raise ValueError("VCD time went backwards")
                if when != tick:
                    flush()
                    tick = when
                continue
            if line[0] in "bBrR":
                value, code = line[1:].split()
            else:
                value, code = line[0], line[1:]
            if code not in signals:
                raise ValueError(f"unknown VCD code: {code}")
            for name, kind, width in signals[code]:
                if kind == "real":
                    pending[name] = format(float(value), ".16g")
                else:
                    if not re.fullmatch("[01xXzZ]+", value) or len(value) > width:
                        raise ValueError(f"invalid VCD value for {name}: {value}")
                    pad = value[0].lower() if value[0] in "xXzZ" else "0"
                    pending[name] = value.lower().rjust(width, pad)
    flush()
    if not timescale or scope or not signals:
        raise ValueError("incomplete VCD declarations")
    rows = sorted(row for names in signals.values() for row in names)
    result = [f"timescale={timescale}"]
    result.extend(f"scope {name}" for name in sorted(scopes))
    result.extend(f"var {kind} {'-' if kind == 'real' else width} {name}"
                  for name, kind, width in rows)
    return result + changes
