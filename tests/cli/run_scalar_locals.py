#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""CODEGEN_SPEC, P15 F4. Check integer locals against the VM and modular arithmetic."""

import argparse
import json
from pathlib import Path
import re
import subprocess
import tempfile

WIDTHS = (1, 7, 8, 9, 15, 16, 17, 31, 32, 33, 63, 64)
PAIRS = ((-1, -1), (0x8000000180018001, 0xffff), (1, -3), (0, 1))


def stimulus():
    lines = ['module top;']
    for w in WIDTHS:
        lines.extend((f'  logic signed [{w-1}:0] a{w}, b{w}, x{w}, y{w}, p{w}, q{w}, r{w};',
                      f'  always_comb x{w} = a{w};',
                      f'  always_comb y{w} = b{w};',
                      f'  always_comb p{w} = x{w} * y{w};',
                      f'  always_comb r{w} = p{w};',
                      f'  always_comb q{w} = (p{w} >>> {min(w-1, 1)}) ^ (x{w} - y{w})'
                      f" ^ ((x{w} - y{w}) == '1 ? {w}'sd1 : {w}'sd0);"))
    lines.append('  initial begin')
    for a, b in (*PAIRS, (None, None)):
        for w in WIDTHS:
            mask = (1 << w) - 1
            if a is None:
                lines.append(f"    a{w}='x; b{w}='z;")
            else:
                lines.append(f"    a{w}={w}'h{a & mask:x}; b{w}={w}'h{b & mask:x};")
        lines.append('    #1;')
        for w in WIDTHS:
            lines.append(f'    $display("%b %b", r{w}, q{w});')
    return '\n'.join([*lines, '  end', 'endmodule', ''])


def expected(state):
    # The product wraps at w bits before the arithmetic shift. The MSB
    # supplies the sign even if the host storage type is wider than w.
    for a, b in PAIRS:
        for w in WIDTHS:
            mask = (1 << w) - 1
            p = (a * b) & mask
            signed = p - (1 << w) if p >> (w - 1) else p
            # Check the width before the next store could hide an unmasked high bit.
            delta = (a - b) & mask
            q = ((signed >> min(w - 1, 1)) ^ delta ^ int(delta == mask)) & mask
            yield f'{p:0{w}b} {q:0{w}b}'
    for w in WIDTHS:
        v = ('0' if state == 2 else 'x') * w
        yield f'{v} {v}'


def run(exe, work, *args):
    p = subprocess.run([exe, *args], cwd=work, capture_output=True, timeout=90)
    assert p.returncode == 0, (args, p.returncode, p.stderr[-1400:])
    return p.stdout


def check(exe, work):
    (work/'widths.sv').write_text(stimulus())
    (work/'design.sir').write_bytes(run(exe, work, '--dump-sir=1', 'widths.sv'))
    for state in (2, 4):
        cache = work/f'cache{state}'
        for wave_flags in ([], ['--wave-glitches']):
            reference = None
            for tier in ('--tier=vm', '--tier=native', '--tier-check'):
                out = run(exe, work, '--load-sir=design.sir', tier, '--enable-pass=islands', *wave_flags,
                          f'--state={state}', '--seed=1', f'--cache-dir={cache}',
                          '--stats=json', '--report-tier=tier.jsonl', '--wave=signals.vcd',
                          '--report-fusion=regions.json')
                *lines, counts = out.decode().splitlines()
                assert lines == list(expected(state)), (state, tier, wave_flags, lines)
                wave = (work/'signals.vcd').read_bytes().split(b'$enddefinitions $end', 1)[1]
                # PERFORMANCE 3.2. Native instructions replace VM instructions
                # and guarded four-state runs may select known-value islands.
                logical = {k: v for k, v in json.loads(counts).items()
                           if k != 'vm.instrs' and not k.startswith('island.')}
                actual = lines, logical, wave
                if reference is None:
                    reference = actual
                assert actual == reference, (state, wave_flags, tier)
                if tier == '--tier=native':
                    rows = (work/'tier.jsonl').read_text().splitlines()
                    assert sum(json.loads(s)['native_calls'] for s in rows) > 0
                    regions = json.loads((work/'regions.json').read_text())['regions']
                    assert any(r['fused_calls'] for r in regions) == (not wave_flags), (
                        state, wave_flags, regions)
        sources = '\n'.join(p.read_text() for p in cache.rglob('model.cpp'))
        widths = set(re.findall(r'const uint(\d+)_t t\d+ =', sources))
        assert widths == ({'8', '16', '32', '64'} if state == 2 else set()), (state, widths)
        if state == 2:
            assert re.search(r'uint64_t\{t\d+\} \* uint64_t\{t\d+\}', sources)
        assert 'static void fused_member' in sources
        fused = sources.split('static void fused_member', 1)[1].split('void fused_evaluate', 1)[0]
        assert ('const uint' in fused) == (state == 2)
        assert ('W4 t[' in fused) == (state == 4)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--kirimasim', required=True, type=Path)
    with tempfile.TemporaryDirectory() as d:
        check(parser.parse_args().kirimasim.resolve(), Path(d))
