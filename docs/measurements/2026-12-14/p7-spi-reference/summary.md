# SPI AVIP reference check, 2026-12-14

[日本語](summary.ja.md) · [Run settings and waveform hashes](results.json)

**The external timing comparison remains pending.** On the four transfer tests in the [manifest](../../../../bench/uvm/spi_avip.json), kirimasim [ad1930a9](https://github.com/kurochan001/kirimasim/commit/ad1930a9d2a7a193f0e7bec2862143ec6f8a5699) and Xezim [22a8ad2f](https://github.com/aionhw/xezim/commit/22a8ad2f6ca8a3b83fd0f1bd8e95ef6363cade7b) returned zero and reported the same finish times and scoreboard messages. Both reported zero UVM errors and fatal errors. The transfers differed.

| Transfer width | Finish (ns) | Reset, clocks and chip select | MOSI and MISO |
| --- | ---: | --- | --- |
| 8 | 2,210 | Match | Differ |
| 16 | 3,810 | Match | Differ |
| 32 | 7,010 | Match | Differ |
| 64 | 13,410 | Match | Differ |

Only the kirimasim traces contained a settled 1 on either data line. This observation is specific to these builds and settings. The cause is unconfirmed. The base test has no transfers and cannot establish equivalence. A separate maximum-length test also differed in finish time.

We used the same unmodified SPI AVIP and UVM revisions with `UVM_NO_DPI`, seed 0 and a 1 ns / 1 ps time scale. We inspected the six one-bit signals at `SpiHdlTop.spiInterface` in each VCD. For each signal, take its last value at each timestamp, discard repetitions of the preceding value and hash the list of `[time in ps, lowercase value]` pairs as UTF-8 using Python's default `json.dumps` and SHA-256. The data mismatch alone prevents qualification under [PERFORMANCE 2](../../../spec/PERFORMANCE.md). Equivalent assertion and coverage settings have not been confirmed.
