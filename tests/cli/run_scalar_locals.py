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

    check_projections(exe, work)


def check_projections(exe, work):
    # Each wide read below serves several constant slices. Some overlap,
    # straddle a word boundary or come from a descending unpacked array.
    source = """module fields;
  logic [159:0] r, rows [3:1];
  logic [7:0] octets [3:1];
  logic [1:0] idx;
  logic [16:0] a, b, c;
  logic [7:0] d;
  always_comb a = (r[72:56] + r[135:119]) ^ r[103:87];
  always_comb b = rows[1][69:53] ^ rows[1][134:118];
  always_comb c = (rows[3][65:49] + r[128:112]) ^ rows[3][78:62] ^ r[132:116];
  always_comb d = octets[idx] ^ octets[2];
  initial begin
"""
    show = '    #1; $display("%b %b %b %b", a, b, c, d);\n'
    expected = []
    for idx, r in enumerate((0, (1 << 160)-1, 0xa53e7efa76266e54c528a3f15665841a36518fa7,
                             0x0123456789abcdef0123456789abcdef01234567)):
        lo = ((1 << 160)-1) ^ r
        hi = r >> 7
        source += f"    idx={idx}; r=160'h{r:x}; rows[1]=160'h{lo:x}; rows[3]=160'h{hi:x};\n"
        source += "    octets[1]=8'h38; octets[2]=8'h5a; octets[3]=8'hfe;\n" + show
        mask = (1 << 17)-1
        a = ((r >> 56) + (r >> 119)) ^ (r >> 87)
        b = (lo >> 53) ^ (lo >> 118)
        c = ((hi >> 49) + (r >> 112)) ^ (hi >> 62) ^ (r >> 116)
        expected.append((f'{a & mask:017b} {b & mask:017b} {c & mask:017b}',
                         (0, 0x38, 0x5a, 0xfe)[idx] ^ 0x5a))
    source += "    r='z; rows[1]='x; rows[3]='z; octets[3]='x; octets[2]=0;\n"
    (work/'fields.sv').write_text(source + show + '  end\nendmodule\n')
    (work/'fields.sir').write_bytes(run(exe, work, '--dump-sir=1', 'fields.sv'))
    for state in (2, 4):
        cache = work/f'fields{state}'
        lines = [f'{prefix} ' + ('xxxxxxxx' if i == 0 and state == 4 else f'{value:08b}')
                 for i, (prefix, value) in enumerate(expected)]
        unknown = '0' if state == 2 else 'x'
        lines.append(' '.join(unknown * w for w in (17, 17, 17, 8)))
        for tier in ('--tier=vm', '--tier=native', '--tier-check'):
            out = run(exe, work, '--load-sir=fields.sir', tier, '--enable-pass=islands',
                      f'--state={state}', f'--cache-dir={cache}', '--report-tier=fields.jsonl')
            assert out.decode().splitlines() == lines, (state, tier, out, lines)
            if tier == '--tier=native':
                rows = [json.loads(s) for s in (work/'fields.jsonl').read_text().splitlines()]
                assert sum(row['native_calls'] > 0 for row in rows) >= 4, rows
        # The level functions repeat these reads in bodies of their own.
        models = [p.read_text().split('level_words(', 1)[0] for p in cache.rglob('model.cpp')]
        # The variable index keeps the ordinary generated path. Tier checking
        # may use a separate cache entry. Check each two-state model in full.
        assert any('e ? load(ctx,f,' in text for text in models)
        for text in models:
            if state == 2:
                assert len(re.findall(r'const auto\* words\d+ = k->slot_words', text)) == 4
                assert len(re.findall(r'const uint32_t t\d+ = narrow\(load\(words\d+,', text)) == 9
            else:
                assert 'narrow(load(' not in text


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--kirimasim', required=True, type=Path)
    with tempfile.TemporaryDirectory() as d:
        check(parser.parse_args().kirimasim.resolve(), Path(d))
