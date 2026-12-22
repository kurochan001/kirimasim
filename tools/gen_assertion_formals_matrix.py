#!/usr/bin/env python3
# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

"""Replay the widths on both sides of a typed assertion formal (16.8.1, 16.12.18)."""

from itertools import product

from slang_matrix import generate


def cases():
    for kind, width, style in product(("sequence", "property"), (1, 2), ("named", "default")):
        # The sum of two one-bit ones needs two bits. The formal gives
        # the sum its width. The outer 8-bit comparison cannot widen it.
        expected = 2 % (1 << width)
        default = " = a + b" if style == "default" else ""
        args = "" if default else ".item(a + b)"
        body = f"""  bit clk, a, b;
  int hits;
  {kind} check_sum(logic [{width - 1}:0] item{default});
    item == 8'd{expected};
  end{kind}
  cover property (@(posedge clk) check_sum({args})) hits++;
  initial begin
    a = 1; b = 1;
    #1 clk = 1;
    #1 $display("%0d", hits);
  end"""
        key = f"{kind}_{width}_{style}"
        yield key, f"{style} {kind} argument of width {width} in a wider comparison", body, "1"


if __name__ == "__main__":
    generate("assertion_formals", "10.8 16.8.1 16.12.18", cases())
