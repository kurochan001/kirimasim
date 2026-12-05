# P6 M0: what open standard-cell libraries use

[日本語](p6-cell-library-survey.ja.md) · This English text is the main version; the Japanese version follows it, and where they differ, this text holds.

Date: 2026-12-05. Base `c4cac053`. Part (2) and (3) of M0 of the [P6 timing plan](p6-timing-plan.md): which specify and switch-level constructs the Verilog models of open standard-cell libraries use, and what kirimasim, Icarus 13.0 and the standard do with them. Nothing from the libraries is copied into the repository. The counts come from a script that reads the specify blocks with comments removed; it is not part of the repository.

## Sources

| Library | Repository and commit | What was read | Licence (from the repository's LICENSE file) |
| --- | --- | --- | --- |
| SkyWater sky130_fd_sc_hd | google/skywater-pdk-libs-sky130_fd_sc_hd, `ac7fb61f` (2020-11-10) | 163 cells; the specify blocks are in 154 separate `*.specify.v` files | Apache-2.0 |
| GlobalFoundries gf180mcu_fd_sc_mcu7t5v0 | google/globalfoundries-pdk-libs-gf180mcu_fd_sc_mcu7t5v0, `43beb45e` (2022-12-01) | 229 `*.behavioral.v` files with specify blocks | Apache-2.0 |
| IHP sg13g2_stdcell | IHP-GmbH/IHP-Open-PDK, `e73adb40` (2026-11-10), `ihp-sg13g2/libs.ref/sg13g2_stdcell/verilog` | One file of 84 cells, and one file of UDPs | Apache-2.0 |

## Counts

| Construct | sky130 | gf180 | sg13g2 |
| --- | ---: | ---: | ---: |
| Module paths | 1,047 | 2,214 | 267 |
| … parallel (`=>`); no full connection (`*>`) appears | 1,047 | 2,214 | 267 |
| … with 1, 2 or 6 delays | 22, 1,021, 4 | 0, 2,214, 0 | 267, 0, 0 |
| … with `if` | 747 | 1,602 | 70 |
| … `ifnone` | 0 | 345 | 34 |
| … edge-sensitive, with a data source (`+:`, `-:`, `:`) | 75 | 204 | 52 |
| … edge-sensitive with a condition | 0 | 48 | 10 |
| … with `===` or `!==` in the condition | 0 | 1,602 | 0 |
| … `ifnone` written on an edge-sensitive path | 0 | 120 | 0 |
| … `ifnone` (simple) whose pair also has conditional edge-sensitive paths | 0 | 0 | 8 |
| Timing checks, all with a notifier | 232 | 1,926 | 108 |
| … `$setuphold` with delayed signals (nine arguments) | 128 | 0 | 55 |
| … `$recrem` with delayed signals | 22 | 0 | 14 |
| … `$setup`, `$hold` | 0, 0 | 396, 396 | 0, 0 |
| … `$recovery`, `$removal` | 0, 0 | 84, 84 | 0, 0 |
| … `$width`, `$period` | 82, 0 | 786, 180 | 39, 0 |
| … with a condition (`&&&`) | 80 | 1,632 | 0 |
| Negative limits, `PATHPULSE$`, pulse styles, `showcancelled`, edge-control specifiers | none | none | none |
| `trireg`, switches, delays declared on nets | none | none | none |
| Files defining UDPs | 23 | 4 | 1 |

`$skew`, `$timeskew`, `$fullskew` and `$nochange` appear in none of the three.

## What runs today

Observed 2026-12-05 with a dev build of `ea4c35ed`.

- **sg13g2**, the whole cell file and the UDP file, with a testbench for `sg13g2_dfrbp_1`:
  - **kirimasim** stops on 108 timing checks and 10 edge-sensitive paths with a condition, which it reports as unsupported.
  - **Icarus 13.0 with `-gspecify`** warns on each check. It turns each delayed signal into a copy of its original, and runs; the flip-flop works.
- **gf180**, `dffrnq_1` with its functional module:
  - slang rejects the four path conditions written with `===`, because Table 30-1 of 1800-2023 does not list `===` or `!==` among the operators of a path condition. Icarus accepts them.
  - With slang's existing `-Wno-error=specify-condition-expr` (CLI.md, `-W<name>`), the rule becomes a warning and kirimasim lowers those conditions.
  - 120 statements in 36 files (the cells addf, addh, mux2, mux4, sdffq, sdffrnq, sdffrsnq, sdffsnq, xnor2, xnor3, xor2 and xor3) write `ifnone` on an edge-sensitive path, with a comment between the two. 30.4.4.4 allows `ifnone` only on simple paths. slang rejects it with an error that has no warning name, so no option relaxes it, and Icarus 13.0 reports it as not supported. These cells run on neither tool, and kirimasim keeps slang's rejection.
  - The UDP names that the repository's cells use do not match its `models` directory, so the library as its build distributes it was not run.
- **sky130:**
  - The repository's `*.specify.v` files do not match the names in the behavioral models. For example `AWAKE` is `awake` there, and `RESETB_delayed` is `RESET_B_delayed`. The two cannot be compiled together as they stand.
  - The library that the PDK's build assembles was not read; whether it carries these specify blocks is not confirmed.

## Findings for the plan

1. **Delayed signals are needed even with the checks off.** The flip-flops of sky130 and sg13g2 read their data and clock only through the delayed signals that `$setuphold` and `$recrem` create. Without those signals, the flip-flops see z. So the option of M3 that turns the checks off must still drive each delayed signal as a copy of its original, as 31.9.4 says, and the delayed-signal arguments must be accepted from the start. That part of M4 moves forward.
2. **Edge-sensitive paths with a condition** (gf180 48, sg13g2 10) are in M1, and two of the three libraries need them. So is a simple `ifnone` whose pair also has conditional edge-sensitive paths (sg13g2, 8), which 30.4.4.4 allows.
3. **`===` in path conditions** (gf180, 1,602) is outside Table 30-1. kirimasim keeps slang's rejection as the default, and the existing `-Wno-error=specify-condition-expr` already relaxes it. No new option is needed. The reference manual should say so when M1 documents paths.
4. **Every check has a notifier, and the sequential UDPs take it as an input.** M3's notifier writes therefore reach UDP state. In the sg13g2 flip-flop's UDP (`ihp_dff_r`), any change of the notifier makes the stored value x.
5. **Not used by these libraries:** pulse controls, negative limits, edge-control specifiers, the skew and no-change checks, `trireg`, switches and delays declared on nets. They stay in the plan, because the standard and other designs use them, but they can come after what the libraries need.

## Proposed order of the milestones

To be approved as an amendment of the plan's order ("Order and dependencies"):

1. **M3a:** accept every check form, with the option that turns the checks off, and drive delayed signals as copies. Accept the notifier argument.
2. **M1a:** edge-sensitive paths with a condition.

With M3a and M1a, the sg13g2 library runs with the checks off. Then:

3. M3, the checks themselves;
4. the rest of M1;
5. M4;
6. M2;
7. M5;
8. M6;
9. M7;
10. M8.

sg13g2 is the first candidate for M8: it is one file, it changed in 2026, and Icarus 13.0 runs it without timing checks. gf180 is a weaker candidate, because 36 of its files do not compile under slang or Icarus. The candidate still needs the maintainer's approval (item 3 of the plan's approvals).

## Not confirmed

- Whether the libraries that the PDKs' builds assemble (sky130 and gf180) carry the same specify blocks, under which macros, and with which names.
- Whether more of the sky130 and gf180 cells than the ones read here use other constructs; the counts cover only the files listed above.
