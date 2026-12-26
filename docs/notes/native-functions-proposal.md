# Functions in generated code — proposal and result

[日本語](native-functions-proposal.ja.md) · This English text is the main version; the Japanese version follows it, and where they differ, this text holds.

Date: 2026-12-26. Status: **approved on 2026-12-26**. The maintainer asked for this order of P15 on that day, and the questions at the end have their recommended answers under the maintainer's standing approval. It follows [direct marks for wide signals and arrays](wide-slot-marks-proposal.md#next), and belongs to M3 of the [P15 plan](p15-fewer-events-plan.md).

## Summary

- **Before:** generated code could call only small functions, whose arguments and result have at most 64 bits, without loops or variables of their own. A process that calls another function ran in the VM.
- **Now:** generated code also has functions and tasks with local variables, loops, wide values, output arguments, calls of further functions and `unique case`. It also adds, multiplies, shifts and compares values above 64 bits.
- **Gain:** CVA6 takes 11% fewer host instructions per cycle in four-state mode and 13% fewer in two-state mode, with the same output.
- **Cost:** no measured design became slower. Ibex and the 28 small circuits stay within 0.1%.

## 1. What the VM still ran

VM instructions of the first 300 cycles of CoreMark on CVA6, in four-state mode, by the reason in the tier report:

| Reason | Processes before | VM instructions before | Processes now | VM instructions now |
| --- | ---: | ---: | ---: | ---: |
| A call of a function with loops, locals or wide arguments | 26 | 61,686 | 0 | 0 |
| Not tried: a call with an output argument | 1 | 34,612 | 0 | 0 |
| Not tried: the clock of the test bench, a system task | 4 | 27,553 | 4 | 27,553 |
| A loop that counts in a module variable | 2 | 7,854 | 2 | 7,854 |
| Total | 33 | 131,705 | 6 | 35,407 |

Most of what remains belongs to the test bench, not to the processor.

## 2. Which functions are generated

| Feature | Generated |
| --- | --- |
| Local variables and the result, of any width, also written in part at run-time places | Yes |
| Loops with a known number of rounds, `break`, `continue`, early `return` | Yes |
| `input`, `output` and `inout` arguments of any width | Yes, when an output goes to a local variable of the caller |
| Calls of other generated functions | Yes |
| `unique case`, `unique if`, `priority case` | Yes. The report names the process that called |
| A task that never waits | Yes |
| A `static` function, or one that calls itself | No |
| A function that reads or writes a signal of the module | No |
| `ref` arguments, unpacked arrays, `real`, strings, classes | No |
| Division and remainder of values above 64 bits | [Since the same day](#division-and-bit-counts), up to 4,096 bits |
| Power of values above 64 bits | No |

A process that calls a function of the lower rows runs in the VM as before. The tier report names the function.

An automatic function with output arguments also kept its caller out of static islands. When the outputs go to local variables, the call changes nothing that another process can see, so the process may now join.

## 3. Loops that count up to a member of a configuration

Configurable RTL often passes its whole configuration to a function as one wide constant:

```systemverilog
function automatic logic is_cached(config_t cfg, logic [55:0] addr);
  for (int unsigned i = 0; i < cfg.num_regions; i++)
    if (addr >= cfg.base[i] && addr < cfg.base[i] + cfg.size[i]) return 1;
  return 0;
endfunction
```

The function alone does not tell how often its loop runs, but the call does, because `cfg` is a constant there.

```mermaid
flowchart LR
    a["is_cached(CFG, a)"] --> one["function for CFG<br/>3 rounds"]
    b["is_cached(CFG, b)"] --> one
    c["is_cached(OTHER, c)"] --> two["function for OTHER<br/>1 round"]
```

Generated code therefore holds one function for each different constant. Calls with the same constant share it. This applies to constants above 64 bits, and to parts of them such as `CFG.cache`, when the function does not change the argument. A bound that arrives in a narrow argument, such as `f(a, 8)`, still keeps the caller in the VM.

## 4. Arithmetic on wide values

| Operation above 64 bits | How it is generated |
| --- | --- |
| `+`, `-`, unary `-` | Word by word with a carry |
| `*` | By halves of words |
| `<<`, `>>`, `>>>` | By moving bit ranges |
| `<`, `<=`, `>`, `>=` | From the highest word, with the sign |
| `&x`, `\|x`, `^x` and their inverses, `!x`, `x && y`, `x \|\| y` | Over all words |

X and Z follow the reference implementation `valsem`: one unknown bit makes a sum, a product or an order unknown, while `|x` is 1 as soon as one bit is 1. The example above needs this too, because Verilog adds two 64-bit values in 65 bits when the context is that wide.

## 5. Checks

- **Functions and callers:** 29 functions are each called from an `always_comb`, a flip-flop, a continuous assignment, a loop with local variables and a process that runs alone. They run on the VM, in generated code and with `--tier-check`, in both state modes, with X and Z among the inputs.
- **Random designs:** 300 designs whose functions have random arguments, locals, loops, parts and calls of one another gave the same values on every path.
- **Arithmetic:** 36 operators over eight widths from 33 to 200 bits, signed and unsigned, with values at the ends of the range and with unknown bits. 200 random designs mix them with the earlier operations.
- **At the edge of a rule:** 21 functions state whether a process runs in a level function, alone or on the VM.
- **Violations:** the matrix of statements, places and containers now expects generated code for functions, and its random networks call them.
- **Mutants:** 33 new known mistakes are each caught by a test.

## 6. Measurements

Host instructions per simulated cycle in native execution. Ibex runs 433,198 cycles of CoreMark, and CVA6 is measured from cycle 1,000 to 3,000. The output is the same.

| Design | States | Before | Now | Change |
| --- | ---: | ---: | ---: | ---: |
| CVA6 | 4 | 837,744 | 743,100 | −11.3% |
| CVA6 | 2 | 867,813 | 757,323 | −12.7% |
| Ibex | 4 | 93,115 | 93,087 | 0.0% |
| Ibex | 2 | 86,397 | 86,420 | 0.0% |

The 28 daily circuits do not change (−0.1% to +0.1%). CVA6 needs fewer events, because one more process is a member of an island. The first build of CVA6's generated code takes 85 seconds of processor time, 3 more than before.

## Division and bit counts

Four of the 28 daily circuits still ran their loops in the VM after the [next step](shared-bodies-proposal.md). Three of them needed only two kinds of operation, which generated code now has:

- **Bit counts.** `$countones`, `$onehot`, `$onehot0`, `$isunknown` and `$countbits` look like system tasks, but they only read their operands. A process or a function that calls them may now join a static island and be generated.
- **Division and remainder above 64 bits.** A divisor of at most 32 bits divides word by word. Any other divisor goes bit by bit, as in the VM.

| Circuit | Host instructions |
| --- | ---: |
| `fourstate_arith` | −83.2% |
| `wide_divide` | −80.0% |
| `fourstate_mix` | −59.2% |
| the other 25 | −0.2% to +0.1% |

Over the 28 circuits this is 14.2% fewer in the geometric mean. Random designs now contain these operations too, with signs, divisions by 0 and unknown bits, and thirteen new known mistakes are each caught by a test. The fourth circuit, `string_fmt`, formats a string in each round and stays in the VM.

## Next

- **Loops of the test bench.** In 12 of the 28 daily circuits, nearly all of the work is a loop in an `initial` block. The block also prints a result, and one system task keeps the whole block in the VM. Generated code could run the loop and leave the rest to the VM. Done the same day: [loops of the test bench](shared-bodies-proposal.md).
- **Functions that read signals,** and output arguments that go straight to a signal.

## Questions

1. **One generated function for each different wide constant.** *Recommended:* yes. Without it the loops of such functions have no known bound.
2. **A call whose outputs go to local variables has no side effect, so that its process may join an island.** *Recommended:* yes. Such a process then runs once for each change that lasts, as the other members do.
3. **No functions that read signals yet.** *Recommended:* yes. They need the rules for observers inside a function, and no process of Ibex or CVA6 needs them.
