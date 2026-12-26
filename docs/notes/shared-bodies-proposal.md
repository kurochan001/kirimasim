# Loops of the test bench in generated code — proposal and result

[日本語](shared-bodies-proposal.ja.md) · This English text is the main version; the Japanese version follows it, and where they differ, this text holds.

Date: 2026-12-26. Status: **approved on 2026-12-26**. The questions at the end have their recommended answers under the maintainer's standing approval of that day. It follows [functions in generated code](native-functions-proposal.md#next), and belongs to M3 of the [P15 plan](p15-fewer-events-plan.md).

## Summary

- **Before:** one system task such as `$display` kept a whole `initial` block in the VM, with all of its loops.
- **Now:** generated code and the VM run one body in turns. Loops run in generated code, and statements such as `$display` run on the VM.
- **Gain:** the 28 small circuits take 35.3% fewer host instructions in the geometric mean, and the best one 85.8% fewer. Eight of them need less than half of the instructions.
- **Cost:** no measured design became slower: the largest increase is 0.1%. Ibex and CVA6 stay within 0.6%.

## 1. Why another direction

The steps before this one were chosen by Ibex and CVA6. In both, the work is in the RTL. Small test benches are different: in 12 of the 28 small circuits, nearly all of the work is a loop in an `initial` block, and no earlier step of P15 made them faster.

```systemverilog
initial begin
  if (!$value$plusargs("n=%d", n)) n = 1;
  for (int i = 0; i < n; i++) begin
    data = data * 33 + i;
    if (data[7:0] == 8'h3a) hits++;
  end
  $display("hits %0d", hits);
end
```

The generator could already translate this loop. But it took a body as a whole or up to its waits, so `$display` kept the loop on the VM.

## 2. Turns

[![Before, the interpreter runs the whole body because of $display. Now it runs the first part, generated C++ runs every round of the loop, and the interpreter prints. One frame holds the variables for both.](../diagrams/shared-body.svg)](../diagrams/shared-body.svg)

Each basic block of a body is run either by generated code or by the VM. The tier of a block never changes during a run.

| Place | What happens |
| --- | --- |
| Head of a loop that generated code can run | The VM stops there, and generated code goes on |
| A block that only the VM can run | Generated code stops there, and the VM goes on |
| The return of a task that waited | The VM stops there, and generated code goes on when it has the next part |
| A wait such as `#5` or `@(posedge clk)` | Whichever tier reaches it registers it. The next part starts in its own tier |

Local variables stay where they are, because both tiers use the same frame. That includes wide variables and arrays. A temporary value between two blocks cannot cross a change of tier, so such blocks stay on the VM together.

A change of tier costs about as much as a few instructions of the VM. Loops always get generated code. A part without a loop gets it when it ends at a wait. When it ends at a block of the VM instead, it must have at least 12 instructions and be reached again and again.

## 3. Limits and interrupts

Generated code usually takes a checkpoint at each branch. In a loop with a short round that would cost more than the round. A shared body counts its instructions instead:

- At the head of a loop it returns to the kernel after 4,096 instructions. The kernel then looks for an interrupt such as Ctrl-C.
- The count includes the functions that the loop calls.
- Near the limit of `--max-steps` the VM runs the body. The error therefore names the same instruction with and without generated code.

`--tier-check` compares one part at a time: values written, their order, local variables, the number of instructions and the place where the part ends.

## 4. Checks

- **Matrix:** 160 bodies with every form of loop (`for`, `while`, `do`, `repeat`, `forever`, `foreach`, nested, with `break` and `continue`) in every place of a test bench, with waits, reports, system tasks and calls inside. They run on the VM, in generated code and with `--tier-check`, in both state modes.
- **Random test benches:** 270 designs with 2,642 shared bodies gave the same output, waveform and counts on every path.
- **Limits:** the number of steps at which `--max-steps` stops, and Ctrl-C in an endless loop.
- **Tier report:** what it says about each kind of body.
- **Mutants:** 25 new known mistakes are each caught by a test.

## 5. Measurements

Host instructions of native execution in four-state mode, against the step before. All outputs are right.

| Circuit | Change | Circuit | Change |
| --- | ---: | --- | ---: |
| `wide_arith` | −85.8% | `nba_shift` | −3.4% |
| `casez_struct` | −84.4% | `gate_udp` | −2.6% |
| `word_boundary` | −82.5% | `uart_loopback` | −2.6% |
| `packed_slice` | −78.1% | `comb_chain` | −1.7% |
| `large_memory` | −70.7% | `clock_domains` | −1.2% |
| `memory_scatter` | −65.9% | `proc_wait` | −0.7% |
| `resolved_bus` | −64.7% | `mem_rw` | −0.5% |
| `nba_burst` | −60.2% | `large_hierarchy` | −0.2% |
| `hierarchy_fanout` | −28.6% | `dyn_queue` | 0.0% |
| `fifo_stream` | −15.4% | `fourstate_arith` | +0.1% |
| `bus_fabric` | −6.9% | `string_fmt` | +0.1% |
| `stream_pipeline` | −6.4% | `fourstate_mix` | +0.1% |
| `event_fanout` | −5.1% | `wide_divide` | +0.1% |
| `fork_join` | −4.4% | `func_call` | +0.1% |

The geometric mean is −35.3%.

| Design | States | Before | Now | Change |
| --- | ---: | ---: | ---: | ---: |
| Ibex | 4 | 93,116 | 93,102 | 0.0% |
| Ibex | 2 | 86,414 | 86,365 | −0.1% |
| CVA6 | 4 | 751,580 | 746,790 | −0.6% |
| CVA6 | 2 | 764,652 | 759,859 | −0.6% |

Host instructions per simulated cycle; Ibex runs 433,198 cycles of CoreMark, and CVA6 is measured from cycle 1,000 to 3,000.

## Next

What still keeps the work of a circuit on the VM:

| Circuit | Reason |
| --- | --- |
| `string_fmt`, `fourstate_mix`, `fourstate_arith` | A system function such as `$isunknown` or `$sformatf` in each round |
| `wide_divide` | Division and remainder above 64 bits |
| `dyn_queue` | Queues and dynamic arrays |
| `func_call` | A function that calls itself |
| `uart_loopback` | Tasks that wait hold most of the work |

`$isunknown`, `$countones`, `$onehot` and wide division are the next small ones.

## Questions

1. **Instructions are counted instead of a checkpoint at each branch.** *Recommended:* yes. A checkpoint at each branch would take most of the gain. Ctrl-C still stops an endless loop at once.
2. **The VM takes over near `--max-steps`.** *Recommended:* yes, so that the option gives the same error on both paths.
3. **A part that ends at a block of the VM needs 12 instructions.** *Recommended:* yes. Below that, the change of tier costs more than it saves.
