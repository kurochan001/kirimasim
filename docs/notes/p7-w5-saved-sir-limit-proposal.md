# P7 W5: a saved-SIR limit that holds `spi_avip` — proposal

[日本語](p7-w5-saved-sir-limit-proposal.ja.md) · This English text is the main version; the Japanese version follows it, and where they differ, this text holds.

Date: 2026-12-12. Base `93ceb525`. Status: **Approved on 2026-12-12, (a) for both questions. Implemented.** Item W5 of the [baseline note](p7-uvm-baseline.md) (finding F1), approved on 2026-12-12 as the last of five, with option (a), raising the limit, to come back as its own proposal before any code. This note measures what the design needs, proposes the new limits and the amendments of CLI.md and SIR_SPEC that carry them, and the tests.

## Before W5

Format-1 SIR has two limits, which the writer and the reader share so that every design the writer saves can be read back on the same target:

| Limit | Where it is stated | In the code |
| --- | --- | --- |
| Text: 64 MiB (67,108,864 bytes), whitespace and comments included | CLI.md 2.3 | `sir::kMaxTextV1Bytes`; the reader, `print1`, and the driver's reading of `--load-sir` |
| List storage: 128 MiB of vector elements in all | SIR_SPEC (format 1) | `maxListBytes` in `text_v1.cpp`, counted by the writer and by the reader |

A third pair, the temps and blocks of one body, bounds the verifier and is not at issue here.

- **`spi_avip` passes the text limit.** Its format-1 text is 69,488,386 bytes (66.3 MiB), 3.5% over. `--dump-sir=1` refuses it with exit code 2.
- **The message does not say why.** It is "design cannot be represented in SIR format 1", whether the text, the lists or a body is too large. Finding F1 needed a scratch build to learn that the text was the cause.
- **The list storage would come next.** The design's lists take 55,542,056 bytes (53.0 MiB), about 0.80 of its text. With the text limit raised alone, the list limit would refuse a design whose text passes about 160 MiB.

## The experiment

A scratch build of `93ceb525`, not committed, raised the text limit to 256 MiB and kept the list limit. Its version string names `9ca4e89c`, the commit at which the build directory was configured.

- **Sizes.** `--dump-sir=1` wrote `spi_avip` in 69,488,386 bytes. Reading it back counted the same 55,542,056 bytes of lists, and the design ran.
- **Time.** W1's tool timed every condition of the manifest, five runs each, on the cloud host. The load stayed from 0.42 to 0.93, so the series is not exploratory ([record](../measurements/2026-12-12/p7-w5-limit-256/summary.md)). A first series, which also timed `93ceb525` unchanged, was exploratory, its load from 1.01 to 1.12, and was repeated with the scratch build alone; its figures agree.

| Test | From source (s) | From saved SIR (s) | Saved / source | Peak RSS source → saved |
| --- | --- | --- | --- | --- |
| `SpiBaseTest` | 2.108 | 1.232 | 0.58 | 341 → 195 MiB |
| `SpiSimpleFd8BitsTest` | 2.063 | 1.234 | 0.60 | 341 → 195 MiB |
| `SpiSimpleFd16BitsTest` | 2.375 | 1.306 | 0.55 | 341 → 195 MiB |
| `SpiSimpleFd32BitsTest` | 2.221 | 1.292 | 0.58 | 341 → 193 MiB |
| `SpiSimpleFd64BitsTest` | 2.132 | 1.321 | 0.62 | 341 → 193 MiB |

- **Every run ended as the manifest expects,** and each test gave the same standard output from saved SIR as from source.
- **Saving once** took 1.967 s, with a peak RSS of 497 MiB: the text is built in one string before it is written.
- **So compiling once pays from the third test.** Each test from saved SIR takes 0.81 to 1.07 s less than from source (38 to 45%), and saving costs about one compile from source.

## The change

1. **Text: 256 MiB** (268,435,456 bytes), four times the present limit and 3.9 times `spi_avip`.
2. **List storage: 256 MiB,** so that the list limit, at about 0.80 of the text, does not refuse a design before the text limit does.
3. **The message names the limit.** When `--dump-sir=1` refuses a design, the error says which limit refused it: the text limit with its size in bytes, the list storage limit with its size, or a body's temps or blocks. The reader's messages already name the text and list limits.

The limits stay where a file is written or read. The design digest has no limit (CODEGEN_SPEC, P7 W3), so this changes nothing for the island tables.

## The amendments

**CLI.md 2.3:** "The input file is limited to 64 MiB." becomes:

> The input file is limited to 256 MiB (raised from 64 MiB by P7 W5, approved <date>, [proposal](../notes/p7-w5-saved-sir-limit-proposal.md)). `--dump-sir=1` refuses a design that the reader would refuse, with exit code 2 and a message naming the limit: the text size, the list storage of SIR_SPEC, or the temps or blocks of a body.

**SIR_SPEC, format 1:** "vector elements may occupy at most 128 MiB in total" becomes "vector elements may occupy at most 256 MiB in total (raised from 128 MiB by P7 W5, approved <date>)".

## Tests

- **Between the old limit and the new one.** A unit test builds, with the SIR builder, a design whose text is about 100 MiB. It checks that `print1` gives the text, that `parse1` reads it back verified, and that printing that again gives the same bytes.
- **Over the new limit.** The existing unit test of a design over the limit is written in terms of `kMaxTextV1Bytes`, so it follows the new value. It now builds a text over 256 MiB, so its memory and time grow about four-fold; if the sanitizer presets take too long with it, it moves to the nightly jobs.
- **The message.** A unit test checks the reason given for each limit: the text, the lists, and a body.
- **`spi_avip`.** W1's tool times every condition before and after on the maintainer's host; `save` and `saved/<test>` now succeed.
- **Unchanged.** No existing expected value changes; the suite and the rest of ctest run once before the commit.

## Commits

1. The amendments of CLI.md and SIR_SPEC, with `Approved-by`.
2. The two limits, the message, and their tests.
3. The timing record.

No new dependency.

## Questions for the maintainer

1. **The limits.**
   - (a) Text 256 MiB and list storage 256 MiB (recommended: room for designs about 3.9 times `spi_avip`, and the list limit never refuses first).
   - (b) Text 128 MiB, list storage unchanged at 128 MiB: room for about 1.9 times `spi_avip`, one amendment instead of two, and half the memory for the test over the limit.
   - (c) Text 256 MiB alone: the list limit then refuses designs whose text passes about 160 MiB.
2. **The message.**
   - (a) Name the limit that refused the design, and its size (recommended: F1 needed a scratch build to find the cause).
   - (b) Keep the present message.

**Answered on 2026-12-12:** (a) to both: text and list storage limits of 256 MiB each, and a refusal that names the limit and its size.

## Not proposed now

- **Writing without the whole text in memory.** Saving `spi_avip` peaks at 497 MiB because `print1` builds one string. The writer could stream to the output as the design digest does, but then a design refused at the limit would leave part of a file behind. This is left for a later item if the memory matters.
- **A smaller format.** Option (b) of the baseline note, a format 2 that refers to the type table, stays a candidate if reading saved SIR becomes the larger cost.

## Implementation

Commit `19e87741` raises the text and list storage limits to 256 MiB each. The body limits and the format-1 encoding are unchanged. `print1` records the first limit exceeded. If the caller requests a reason for a text or list refusal, the writer counts the full design in a second pass. It streams the bytes to a discard sink just as it streams them to the design digest. For an oversized body it identifies the first process or subroutine and reports its temp and block counts.

- A design with nine 8 MiB slot names passed verification on readback and printed again byte for byte. Unit tests cover the refusals for text, lists, a process and a subroutine. The W3 digest and island tables still work beyond the file limit.
- At the CLI, a synthetic design with exactly 268,435,456 canonical bytes read back and printed with the same SHA-256. An input one byte over and a canonical output one byte over each gave exit code 2 and empty standard output.
- A separate body with 1,048,576 temps and 16,384 blocks round-tripped. With one more block the refusal named process `@0` and both counts.
- All 24 checks in `python3 tools/local_ci.py` passed on macOS. CTest passed 19,328 tests each on dev, ASan and UBSan, and 19,329 on release. The large tests remain in these presets. Existing expectations are unchanged.

### Timing `spi_avip`

On 2026-12-12, the W1 tool compared release builds of `504c633b` (A, before) and `ca33276f` (B, after) on the maintainer’s macOS host. Each condition ran five times after one warm-up. The one-minute load during the [recorded series](../measurements/2026-12-12/p7-w5-implemented/summary.md) ranged from 7.24 to 8.48, within the limit of 9.0. The series is not exploratory.

A refused to save with exit code 2 and `kirimasim: error: design cannot be represented in SIR format 1`. B saved 69,488,386 bytes in a median of 0.807 s with median peak RSS of 436 MiB. Every test run met the manifest. For each test the standard output had the same SHA-256 from source on A and B and from saved SIR on B. A separate byte comparison also matched the three outputs for each test and reproduced the saved file on readback.

| Test | A source (s) | B source (s) | B saved (s) | B saved / source | B peak RSS (MiB, source → saved) |
| --- | --- | --- | --- | --- | --- |
| `SpiBaseTest` | 0.880 | 0.863 | 0.435 | 0.50 | 324 → 271 |
| `SpiSimpleFd8BitsTest` | 0.870 | 0.871 | 0.462 | 0.53 | 325 → 273 |
| `SpiSimpleFd16BitsTest` | 0.881 | 0.884 | 0.459 | 0.52 | 325 → 291 |
| `SpiSimpleFd32BitsTest` | 0.889 | 0.933 | 0.475 | 0.51 | 325 → 272 |
| `SpiSimpleFd64BitsTest` | 0.927 | 0.928 | 0.481 | 0.52 | 325 → 273 |

On B, running from saved SIR took 47 to 50% less time per test by median than running from source. This comparison excludes the one-time save. For one run of all five tests, the sum of the medians is 4.478 s from source and 3.119 s with one save and five replays, a reduction of 30.4%. These sums estimate the total time.

The tool subtracts the base test median when estimating time per transfer. On A the 8-bit median was slightly below the base median, so the negative estimate does not resolve the cost of a transfer. The comparison above uses whole-test times.

## Not confirmed

Memory use for a real UVM design near the limit and timings on other hosts remain unconfirmed.
