# Override a top-level parameter from the command line — proposal

[日本語](parameter-override-proposal.ja.md) · This English text is the main version; the Japanese version follows it, and where they differ, this text holds.

Date: 2026-12-24. Base `6b29ebac3`. Status: **approved on 2026-12-24**, both [questions](#questions) as recommended.

## Summary

- **Today** a run with another width or depth needs a change of the source. Icarus Verilog (`-Ptop.W=5`), Verilator (`-GW=5`) and Xezim (`-gW=5`) take it from the command line.
- **Proposed:** `-G<name>=<value>`, the spelling of slang and Verilator.
- **slang already applies the value.** kirimasim passes the option on and adds the checks that slang leaves out.

```console
$ kirimasim -GWIDTH=16 -GNAME='"fast"' fifo_tb.sv
```

## Rules

1. **Form.** `-GW=5` or `-G W=5`. It may be given more than once, for different parameters.
2. **Which modules.** Every top module that has a parameter of this name. Instances below the top are not changed.
3. **Value.** A constant expression of SystemVerilog: `16`, `4'b1x0z`, `1.25`, `3+4`. A string needs its own quotes. The value is converted to the parameter's type, as in an instantiation. Parameters of enumeration, packed structure and unpacked array types work too, for example `-GMODE=pkg::FAST`.
4. **Commands.** Everything that reads source: a run, `parse`, `inspect`, `lib-create` and `--dump-sir`. With `--load-sir` it is an error, because the parameters are already fixed there.

### Errors

| Input | slang today (prototype) | Proposed |
| --- | --- | --- |
| No top module has the name | Ignored without a message | **Error** that names the parameter. Verilator and Icarus Verilog report one too |
| The name is a `localparam` | **Changes it** | **Error** (6.20.4) |
| The same name twice | Takes the first without a message | **Error** |
| A type parameter, no value, or no `=` | Error | The same error |
| A path such as `top.u.W=5` | Works as a `defparam` | **Error.** The source can say it with `defparam` |

All of them end with code 2 before the simulation.

## Where it is decided

`front` checks the names against the parameters of the elaborated top modules, so the rule is in one place for every command. slang needs no patch. `inspect` and `lib-create` have option lists of their own, which get the option too.

**Amendment of CLI.md 2.1,** a row of the table: "`-G<name>=<value>`, `-G <name>=<value>` | Override a parameter of every top module that has it. The value is a constant expression; a string keeps its quotes. A name that no top module has, a `localparam`, a type parameter, a path or a repeated name is an error."

## Tests

A matrix in `tests/cli/`: kind of parameter (integral, 4-state, `real`, `string`, enumeration, `localparam`, type) × value × number of top modules × command, and each error above. The result file (`--result`) already records the arguments.

## Not confirmed

- Whether cocotb's runner should pass its `parameters` with this option. The runner support for kirimasim was not looked at.

## Questions

1. **Add `-G` with these rules?** *Recommended:* yes, in the next version.
2. **Reject a path such as `top.u.W=5`?** *Recommended:* yes. It can be allowed later, but not taken back.
