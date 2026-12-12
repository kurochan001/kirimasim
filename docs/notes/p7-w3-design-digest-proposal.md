# P7 W3: the design digest of the island tables — proposal

[日本語](p7-w3-design-digest-proposal.ja.md) · This English text is the main version; the Japanese version follows it, and where they differ, this text holds.

Date: 2026-12-12. Base `fc4437d3`. Status: **approved on 2026-12-12**, all three questions (a); the amendment below is in CODEGEN_SPEC. Implemented the same day ([Implementation](#implementation)). Item W3 of the [baseline note](p7-uvm-baseline.md) (finding F2), approved on 2026-12-12 as the third of five. This note gives the rule, the amendment of CODEGEN_SPEC that carries it, and the tests.

## What happens now

CODEGEN_SPEC ("Tier 2, first version") keys the analysis tables with, among other things, the SHA-256 of the exact canonical SIR (format 1). It also says that a consumer recomputes that digest. The code does this in three places:

| Where | What it does | When |
| --- | --- | --- |
| `analyzeIslands` through `makeTableKey` | Prints the whole design with `sir::print1` and hashes the text | Every run with islands on, the VM tier included |
| `matchesIslandAnalysis` through `BoundTables::bind` | Prints and hashes the design again, to check the table | Each native model that `codegen::makeModel` makes |
| The native cache and `vm::attachModule` | Take the digest from the table's key | Native and checked runs |

- **Large designs.** `sir::print1` gives nothing for a text over 64 MiB, the limit of saved SIR (CLI.md 2.3). `makeTableKey` then has no key and `analyzeIslands` returns no table, so a design that large runs without islands, on both tiers, with no message. `spi_avip`'s text is 69.5 MB.
- **The cost.** In the baseline, the key took 0.26 s of an 8-bit test's 2.53 s (10%) and gave nothing. Where the print succeeds, printing and hashing 69 MB took about a quarter of the stack samples of a run from saved SIR.
- **One shortcut already exists.** Commit `0e6d4da2` lifted the limit for the coverage format's identity only, by printing without it.

## The experiment

A scratch build of `fc4437d3`, not committed, put a zero digest in the key instead of printing and hashing. So the VM tier had island tables for `spi_avip`, with no digest. W1's tool timed it against `fc4437d3` unchanged, in one series, alternating, five runs of each condition. This was on the cloud host, with the load at most 0.97, so the series is not exploratory. [Record](../measurements/2026-12-12/p7-w3-no-digest/summary.md).

| From source | Now (s) | No digest (s) | Ratio | Peak RSS now → no digest |
| --- | --- | --- | --- | --- |
| `lower` (no run) | 1.94 | 1.84 | 0.947 | 491 → 334 MiB |
| `SpiBaseTest` | 2.33 | 2.17 | 0.935 | 491 → 335 MiB |
| `SpiSimpleFd8BitsTest` | 2.37 | 2.20 | 0.925 | 491 → 335 MiB |
| `SpiSimpleFd64BitsTest` | 2.40 | 2.29 | 0.957 | 490 → 335 MiB |

- **Speed and output.** Every run of both builds ended as the manifest expects, with the same standard output test by test, now with island tables on the VM tier.
- **Memory.** Peak RSS fell by 156 MiB, a third. Most of it is the string that the failing print fills to 64 MiB, and the space its growth needs.

## The rule

1. **Tables used within one VM run carry no design digest.** The run makes them from its own verified design and uses them itself. The digest protects a table that meets another design, and no such table exists here.
2. **When a run needs the digest, it computes it once.** That is the native tier, `--tier-check`, the native cache, and any table that leaves the run. The canonical writer streams the text into SHA-256 in chunks, with no size limit and no string of the whole design. The run passes that one value to every consumer, and `BoundTables::bind` compares the table's key with it instead of printing the design again.
3. **No limit.** The 64 MiB limit stays where a file is read or written (CLI.md 2.3, W5). The digest has no limit, so a design of any size gets island tables, on both tiers.

**The one place.** It is `analysis::analyzeIslands` with `makeTableKey`, which receive the digest or its absence from the caller. The streamed digest is `analysis::designDigest(const sir::VerifiedDesign&)`, over a chunked output of the canonical writer, `sir::write1`. `print1` becomes that writer into a string, with the limit.

## The amendment

**CODEGEN_SPEC, "Tier 2, first version":** the sentence "A consumer derives the expected key from its current run and recomputes the design digest." becomes:

> A consumer derives the expected key from its current run. Within one run, the design digest is computed at most once, from the canonical text streamed into SHA-256 with no size limit, and every consumer of that run compares with that value. Tables that one VM run makes and uses carry no design digest; a table that generated code, the native cache or a library is checked against carries it (P7 W3, approved <date>, [proposal](../notes/p7-w3-design-digest-proposal.md)).

## Tests

- **The streamed digest.** A unit test checks that `designDigest` equals `contentDigest(*print1(d))` for the designs of `tests/dump_sir/`, which `print1` can hold, and that `write1` gives the same bytes as `print1` for them.
- **Large designs.** A unit test builds, with the SIR builder, a design whose canonical text passes 64 MiB. It checks that `print1` gives nothing, that `designDigest` gives a value, and that `analyzeIslands` gives a table with that digest. How long the test takes is not measured; if it takes more than a few seconds, it runs in the nightly jobs.
- **Island tables on the VM tier.** A unit test checks that a VM run's table has no digest, and that the members are those of a table made with the digest.
- **The native tier.** The existing tests of `--tier=native` and `--tier-check` keep passing, now with one digest per run.
- **The suite and W1's tool.** The suite runs once before the commit. `spi_avip` is timed before and after on the maintainer's host.

## Commits

1. The amendment, with `Approved-by`.
2. `sir::write1`, the incremental SHA-256 and `analysis::designDigest`, with their tests.
3. The key without a digest on the VM tier, the one digest per run, `BoundTables::bind` comparing with it, and their tests.

No new dependency.

## Questions for the maintainer

1. **Tables of a VM run.**
   - (a) No design digest (recommended: the table never meets another design, and this saves 0.26 s and 156 MiB on `spi_avip`).
   - (b) Keep a digest on every table, streamed and without the limit. That still costs about 0.6 s on `spi_avip`: the scratch build of the baseline, which printed and hashed in full, spent 0.36 s more than the failing print.
2. **The checks of the native tier.**
   - (a) One digest per run, which every consumer compares with (recommended: `bind` prints the same design a second time today).
   - (b) Keep recomputing in each consumer, as CODEGEN_SPEC says now, with the streamed digest.
3. **How the digest is made.**
   - (a) The canonical writer streams chunks into an incremental SHA-256 (recommended: no 69 MB string, so no 156 MiB peak).
   - (b) Print without the limit into one string, as the coverage identity does. This is simpler, but keeps the memory.

**Answered on 2026-12-12:** (a) to all three.

## Implementation

Two commits after the amendment, as planned:

- "Stream the canonical SIR into SHA-256": `sir::write1` hands the canonical text to a sink in pieces of about 1 MiB, with no limit, and `print1` is the same writer into one string, with the limit; `analysis::Sha256` and `analysis::designDigest`.
- "Compute the design digest once per run, none on VM tables": `TableKey::design` is optional, and `analyzeIslands` takes the digest or its absence from its caller. The driver computes the digest only when it generates code (`--tier=native`, `--tier=auto` or `--tier-check`) and passes it to the code generator and the native cache; `BoundTables::bind` compares with it. `lib-create` computes it once: its tables leave its process, in the library's binding, so they carry it.

The tests are those listed above, with one change: the check that `write1` gives the bytes of `print1` for the designs of `tests/dump_sir/` is in that directory's round-trip tool, which runs for each design, rather than in a unit test. The large-design test, 72 MiB of text, takes 1.2 to 1.4 s in the release build on the cloud host, so it stays among the unit tests.

On the cloud host, release preset: all 18,804 ctest tests pass, the suite's 16,589 among them, and the static steps of `tools/local_ci.py` pass. The dev, asan and ubsan presets and clang-tidy were not run.

W1's tool timed `fc4437d3` (A) against the W3 build (B) on the same host ([record](../measurements/2026-12-12/p7-w3-implemented-repeat/summary.md)). B was built at `cf220d44`, the second commit above before it was rebased onto the commits of #203 from `42dbe4ae` on, whose code changes are in `src/vm/` and `src/front/` (the defaults of elements and members); the W3 code is the same. A's version string names `c0a5b387`, the commit at which its build directory was configured; its code is `fc4437d3`'s. The first series was exploratory, its 1-minute load reaching 1.01, over the limit of 1.0 in 26 of 160 readings ([record](../measurements/2026-12-12/p7-w3-implemented/summary.md)), so it was repeated, as PERFORMANCE 5.3 asks, once the host was quiet. In the repeat the load stayed from 0.50 to 0.98, and the table below is from it. In both series every run ended as the manifest expects, with the same standard output from both builds.

| Condition | A (s) | B (s) | B/A | Peak RSS A → B |
| --- | --- | --- | --- | --- |
| lower | 2.121 | 1.910 | 0.90 | 489 → 332 MiB |
| source/SpiBaseTest | 2.461 | 2.292 | 0.93 | 489 → 333 MiB |
| source/SpiSimpleFd8BitsTest | 2.526 | 2.303 | 0.91 | 489 → 333 MiB |
| source/SpiSimpleFd16BitsTest | 2.558 | 2.370 | 0.93 | 489 → 333 MiB |
| source/SpiSimpleFd32BitsTest | 2.734 | 2.477 | 0.91 | 489 → 333 MiB |
| source/SpiSimpleFd64BitsTest | 2.713 | 2.421 | 0.89 | 489 → 333 MiB |

A ran 6 to 16% slower than in the first series, while the ratios of B to A, there 0.89 to 0.93 from source, stayed in the same range. Parsing does not reach the islands and took 0.435 and 0.434 s. The gain, 7 to 11%, is a little more than the scratch build's 5 to 8%, within the noise of a cloud host; the memory is about 156 MiB less, as in the scratch build. Saved SIR still refuses the design: that is W5.

## Not confirmed

- **The native tier.** Its time on `spi_avip`, and whether `--tier=auto` runs any of it natively.
- **RTL designs.** The size of Ibex's and CVA6's canonical text, and so how much the key costs them today.
- **The streamed digest.** The time of the digest alone, for a 69 MB design. The estimate above comes from the difference of two builds.
- **The sanitizers.** The time of the large-design test under the asan and ubsan presets.
