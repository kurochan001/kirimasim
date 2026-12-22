#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

"""Replay one-bit postfix updates in a constant function (11.4.2, 13.4.3)."""

from itertools import product

from slang_matrix import generate


def cases():
    for domain, part, step in product(("bit", "logic"), ("scalar", "select"), (1, -1)):
        up = step == 1
        initial = int(up)
        # Cross the representable bound in either direction. Check the
        # returned bit independently from the width of the updated value.
        base = 0b10001 | initial << 2
        state = (f"{domain} [4:0] data = 5'd{base};" if part == "select"
                 else f"{domain} data = {initial};")
        value = "data[2]" if part == "select" else "data"
        op = "++" if up else "--"
        after = base ^ 4 if part == "select" else (initial + step) % 2
        body = f"""  function automatic int measure();
    {state}
    int old;
    old = {value}{op};
    return old * 100 + int'(data);
  endfunction
  localparam int result = measure();
  initial $display("%0d", result);"""
        name = f"{domain}_{part}_{'up' if up else 'down'}"
        yield name, f"postfix {op} on a {domain} {part} at its bound", body, str(initial * 100 + after)


if __name__ == "__main__":
    generate("constant_updates", "11.4.2 13.4.3", cases())
