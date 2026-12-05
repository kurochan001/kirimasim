# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""cocotb over the objects of P5.6 slice 3: the classes cocotb picks from the
VPI types, values of each type, bits and ranges of vectors, the elements
and ranges of arrays, and a generate scope. Each step is recorded, and the
runner compares the record with Icarus 13.0's."""

import json
import os
from pathlib import Path
import cocotb
from cocotb.triggers import ReadOnly, ReadWrite, Timer
from cocotb.simtime import get_sim_time


@cocotb.test()
async def types_and_arrays(dut):
    """Read and write variables of each type, bits, elements and ranges."""
    events = []
    width = int(os.environ["KIRIMASIM_TEST_WIDTH"])
    tick = int(os.environ["KIRIMASIM_TEST_TICK_PS"])

    async def settle():
        await ReadWrite()
        await ReadOnly()

    def observe(event, value):
        events.append([event, int(get_sim_time(unit="ps")), str(value)])
        Path(os.environ["KIRIMASIM_TEST_TRACE"]).write_text(json.dumps(events))

    def shape(handle):
        try:
            size = len(handle)
        except TypeError:  # a real has no length
            size = None
        return [type(handle).__name__, size]

    await Timer(tick, unit="ps")
    for name in ("count", "flags", "tiny", "ratio", "words", "drive", "clk", "link"):
        observe("class " + name, shape(getattr(dut, name)))
    # The class of an enumeration is left out of the record: Icarus 13.0
    # gives it an integer type, which cocotb maps to IntegerObject, where
    # IEEE 1800-2023 37.17 and Annex M give vpiEnumVar, which cocotb maps to
    # EnumObject.
    if cocotb.SIM_NAME != "Icarus Verilog":
        assert type(dut.state).__name__ == "EnumObject", type(dut.state).__name__
    observe("count", int(dut.count.value))
    observe("flags", dut.flags.value)
    observe("tiny", int(dut.tiny.value))
    observe("ratio", float(dut.ratio.value))
    observe("state", int(dut.state.value))
    dut.count.value = -7
    dut.flags.value = 0x3C
    dut.tiny.value = -100
    dut.ratio.value = 2.25
    dut.state.value = 2
    await settle()
    observe("written", [int(dut.count.value), str(dut.flags.value), int(dut.tiny.value),
                        float(dut.ratio.value), int(dut.state.value)])
    await Timer(tick, unit="ps")

    # The bits of a vector, from its range.
    observe("drive range", [dut.drive.range.left, dut.drive.range.right])
    observe("flags range", [dut.flags.range.left, dut.flags.range.right])
    left = dut.drive.range.left
    dut.drive.value = 0
    await settle()
    await Timer(tick, unit="ps")
    dut.drive[left].value = 1
    await settle()
    observe("drive bit", [str(dut.drive.value), str(dut.drive[left].value),
                          type(dut.drive[left]).__name__])
    await Timer(tick, unit="ps")

    # The elements of arrays.
    observe("words", [len(dut.words), dut.words.range.left, dut.words.range.right])
    observe("cells", [len(dut.leaf.cells), dut.leaf.cells.range.left,
                      dut.leaf.cells.range.right])
    for index, element in enumerate(dut.words):
        element.value = index + 3
    await settle()
    observe("words read", [int(element.value) for element in dut.words])
    observe("word class", shape(dut.words[1]))
    await Timer(tick, unit="ps")

    # A generate scope and a variable inside it.
    observe("scope", type(dut.g).__name__)
    dut.g.inner.value = 2
    await settle()
    observe("inner", [int(dut.g.inner.value), type(dut.g.inner).__name__])
    observe("members", sorted(member._name for member in dut.g))
