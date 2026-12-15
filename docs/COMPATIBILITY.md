# Revisions run together

[日本語](COMPATIBILITY.ja.md) · This English text is the main version; the Japanese version follows it, and where they differ, this text holds.

Written on 2026-12-07 at commit `511d3692`. The repositories of the kirimasim series move on their own `main` branches, and only kirimasim makes releases so far. This page lists the revisions that each repository was last run with, so that a result can be reproduced. A combination that is not listed here has not been run together: treat it as not confirmed.

## Pins in kirimasim

| What | Revision | Where it is set |
| --- | --- | --- |
| slang, the front end | The fork `kurochan001/slang` at tag `kirimasim-ee345d42-4` (`6605778a`): upstream `ee345d42` with thirty-eight patches | `cmake/Dependencies.cmake`; the [patch ledger](notes/slang-patches.md) |
| kirimasim-tests, the P1 gate population | `41085fe3432b` | `tests/gates/p1_population.txt`, read by `nightly.yml` |
| sv-tests | `15490e95fd97` | `nightly.yml`: the sv-tests gate and the fuzz seeds |

## What each repository last ran with

| Repository | kirimasim | Other revisions | How it chooses | Where to check |
| --- | --- | --- | --- | --- |
| [kirimasim-tests](https://github.com/kurochan001/kirimasim-tests) | The latest `main`, built every night | The other simulators that its README names | Nightly follows `main` | Its `.github/workflows/nightly.yml` |
| [kirimasim-uvm-tests](https://github.com/kurochan001/kirimasim-uvm-tests) | The latest full source run: the development build `5fc42115` of 2026-12-06, after 0.5.0 and before 0.6.0. The run before it used `f4013f2c`, "Release kirimasim 0.5.0", an ancestor of the tag `v0.5.0` (`ec31382c`) | Suite revision `e80f62d1`; the pinned UVM library, `third_party/uvm.lock` | Recorded run by run | The results table of its README |
| [kirimasim-ams](https://github.com/kurochan001/kirimasim-ams) | `v0.5.0` (`ec31382c`) in CI; the latest `main` in Nightly | kirimaspice `60c52d5b` in CI and its `main` in Nightly; Icarus Verilog 13.0 | Pinned in `ci.yml`; Nightly follows `main` | Its `.github/workflows/ci.yml` and `nightly.yml` |
| [lsi-verification-handbook](https://github.com/kurochan001/lsi-verification-handbook) | The latest `main`, or a commit given to the workflow | None | The workflow input; empty means the latest `main` | Its `.github/workflows/kirimasim.yml` |
| [kirimasim-regress](https://github.com/kurochan001/kirimasim-regress) | The latest `main`, through its kirimasim adapter (its M1) | None | Follows `main` | The table of simulators in its README |
| [kirimasim-fmi](https://github.com/kurochan001/kirimasim-fmi) | None: it does not run kirimasim | None | None | Its README |
| [kirimasim-bench](https://github.com/kurochan001/kirimasim-bench) | None yet: made on 2026-12-07, it has no results | The other simulators it compares, pinned in its lock file | Each session records the version or commit it ran | Its `results/` folder, once it has one |

[kirimaspice](https://github.com/kurochan001/kirimaspice) does not depend on kirimasim. It has made no release yet, so the row of kirimasim-ams names it by commit.

## Keeping this page current

- A commit that changes one of the pins in the first table changes its row in the same commit.
- When another repository changes the revision of kirimasim it runs with, its row here is changed, and so is the date at the top.
- When another repository makes its first release, its rows name the tag as well as the commit.
- `tools/check_compatibility.py` checks the first table against the three files that set its pins, in both languages, in the lint job and in local CI; it reads no network. A row of the second table is checked by reading the file that its last column names.
