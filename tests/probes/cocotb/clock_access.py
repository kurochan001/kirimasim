# Copyright (c) 2026 The kirimasim Authors
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
"""Independent cocotb stimulus for the VPI acceptance runner."""

import json
import os
from pathlib import Path
import cocotb
from cocotb.handle import Force, Release
from cocotb.triggers import NextTimeStep, ReadOnly, ReadWrite, RisingEdge, Timer, ValueChange
from cocotb.simtime import get_sim_time

@cocotb.test()
async def follow_clock(dut):
    """Compare observable clock, storage and callback behavior at the VPI boundary."""
    events = []
    width = int(os.environ["KIRIMASIM_TEST_WIDTH"])
    tick = int(os.environ["KIRIMASIM_TEST_TICK_PS"])

    async def settle():
        await ReadWrite()
        await ReadOnly()

    def observe(event, value):
        events.append([event, int(get_sim_time(unit="ps")), str(value)])
        Path(os.environ["KIRIMASIM_TEST_TRACE"]).write_text(json.dumps(events))

    assert dut._name == "top"
    await Timer(tick, unit="ps")
    assert int(dut.drive.value) == 0
    assert int(dut.leaf.WIDTH.value) == width
    assert int(dut.leaf.COUNT.value) == width + 2
    assert dut.leaf.LABEL.value == b"busio" and dut.leaf.SCALE.value == 1.625
    observe("parameter", int(dut.leaf.COUNT.value))
    assert {"clk", "leaf", "drive", "link"} <= {member._name for member in dut}
    observe("start", dut.drive.value)
    pattern = ("Z01X" * width)[:width]
    word = int(("01101" * width)[:width], 2)
    dut.drive.value = pattern
    await settle()
    assert str(dut.link.value) == pattern
    assert str(dut.high_bits.value) == pattern[:3]
    observe("select", dut.high_bits.value)
    observe("propagate", dut.link.value)
    await Timer(tick, unit="ps")
    dut.leaf.cells[-2].value = word
    await settle()
    assert int(dut.leaf.cells[-2].value) == word
    assert int(dut.leaf.cells[-1].value) == 0
    observe("memory", dut.leaf.cells[-2].value)
    await Timer(tick, unit="ps")
    dut.link.value = Force(word)
    await settle()
    assert int(dut.link.value) == word
    observe("forced", dut.link.value)
    await Timer(tick, unit="ps")
    dut.drive.value = word ^ ((1 << width) - 1)
    await settle()
    assert int(dut.link.value) == word
    await Timer(tick, unit="ps")
    dut.link.value = Release()
    await settle()
    assert int(dut.link.value) == word ^ ((1 << width) - 1)
    observe("released", dut.link.value)
    await RisingEdge(dut.clk)
    observe("rising", int(dut.clk.value))
    await ReadOnly()
    assert int(dut.reset.value) == 1 and int(dut.sampled.value) == 0
    await NextTimeStep()
    await ValueChange(dut.clk)
    observe("falling", int(dut.clk.value))
    assert events[-2][1:] == [5000, "1"]
    assert events[-1][1:] == [10000, "0"]
    await RisingEdge(dut.clk)
    await ReadOnly()
    assert int(dut.reset.value) == 0 and int(dut.sampled.value) == 1
    observe("after_reset", int(dut.sampled.value))
