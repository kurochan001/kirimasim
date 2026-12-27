# Revisions run together

[日本語](COMPATIBILITY.ja.md) · This English text is the main version; the Japanese version follows it, and where they differ, this text holds.

Updated 2026-12-17 for `main` at `8ebbc67a0c9c`. Each project selects its own revisions. A moving branch describes the workflow, while a tag or commit identifies a recorded input. Unlisted combinations are unconfirmed.

## Pins in kirimasim

| What | Revision | Where it is set |
| --- | --- | --- |
| slang, the front end | The fork `kurochan001/slang` at tag `kirimasim-93c005b9-13` (`cf72559c`): upstream `93c005b9` with eighty-three patches | `cmake/Dependencies.cmake`; the [patch ledger](notes/slang-patches.md) |
| kirimasim-tests, the P1 gate population | `41085fe3432b` | `tests/gates/p1_population.txt`, read by `nightly.yml` |
| sv-tests | `15490e95fd97` | `nightly.yml`: the sv-tests gate and the fuzz seeds |

## Recorded combinations and selection rules

| Repository | kirimasim | Other revisions | How it chooses | Where to check |
| --- | --- | --- | --- | --- |
| [kirimasim-tests](https://github.com/kurochan001/kirimasim-tests) | The latest `main`, built every night | The other simulators that its README names | Nightly follows `main` | Its `.github/workflows/nightly.yml` |
| [kirimasim-uvm-tests](https://github.com/kurochan001/kirimasim-uvm-tests) | Nightly builds `main` | UVM 2020.3.2 since December 13. [P5](notes/p5-exit.md) and [SPI timing](BENCHMARKS.md#p7-g6) used 2020.3.1 | The suite pins UVM independently | [Nightly results](https://github.com/kurochan001/kirimasim-uvm-tests#nightly-results) |
| [kirimasim-ams](https://github.com/kurochan001/kirimasim-ams) | `v0.5.0` (`ec31382c`) in CI; the latest `main` in Nightly | kirimaspice `60c52d5b` in CI and its `main` in Nightly; Icarus Verilog 13.0 | Pinned in `ci.yml`; Nightly follows `main` | Its `.github/workflows/ci.yml` and `nightly.yml` |
| [lsi-verification-handbook](https://github.com/kurochan001/lsi-verification-handbook) | The latest `main`, or a commit given to the workflow | None | The workflow input; empty means the latest `main` | Its `.github/workflows/kirimasim.yml` |
| [kirimasim-regress](https://github.com/kurochan001/kirimasim-regress) | The latest `main`, through its kirimasim adapter (its M1) | None | Follows `main` | The table of simulators in its README |
| [kirimasim-fmi](https://github.com/kurochan001/kirimasim-fmi) | None: it does not run kirimasim | None | None | Its README |
| [kirimasim-bench](https://github.com/kurochan001/kirimasim-bench) | Ubuntu CI ran kirimasim on Ibex | Icarus, Verilator and GCC 13.2.0 | The harness records each build. The December 12 W2 correction changed the expected output. | [W2](https://github.com/kurochan001/kirimasim-bench/tree/main/workloads/w2) |
| [kirimasim-unr](https://github.com/kurochan001/kirimasim-unr) | 0.6.1 | Result and coverage files | U0 scans missed points and U1 replays witnesses | [Development status](https://github.com/kurochan001/kirimasim-unr#development-status) |

[kirimaspice](https://github.com/kurochan001/kirimaspice) is an input to kirimasim-ams. The [kirima-meta baseline](https://github.com/kurochan001/kirima-meta/blob/main/manifest.lock.json) `2026.12.1` pins kirimasim `2fc029a5`. No integration run is recorded for that baseline.

## Keeping this page current

- A commit that changes one of the pins in the first table changes its row in the same commit.
- When another repository changes the revision of kirimasim it runs with, its row here is changed, and so is the date at the top.
- When another repository makes its first release, its rows name the tag as well as the commit.
- `tools/check_compatibility.py` checks the first table against the three files that set its pins, in both languages, in the lint job and in local CI; it reads no network. A row of the second table is checked by reading the file that its last column names.
