# spi_avip: UVM workload timing

2026-12-12T22:54:18+0900. 5 timed runs of each condition after one untimed run. Load limit 9.0: not passed.

- A: kirimasim 0.6.1 (commit 504c633b1ef9), built with AppleClang 21.0.0.21000401
- B: kirimasim 0.6.1 (commit ca33276fa240), built with AppleClang 21.0.0.21000401
- Machine: Apple M5 Max, 18 logical CPUs, 128 GiB, macOS-27.2.1-arm64-arm-64bit-Mach-O
- Workload: https://github.com/mbits-mirafra/spi_avip at 04d4c3ad; UVM 2020.3.1 at 78c06547

## Outcomes

Every run ended as the manifest expects.

- A refused to save the design: kirimasim: error: design cannot be represented in SIR format 1

## Times

Median (range) and median peak RSS.

| Condition | A (s) | B (s) | B/A |
| --- | --- | --- | --- |
| parse | 0.203 (0.200–0.223), 176 MiB | 0.202 (0.194–0.211), 176 MiB | 0.997 |
| lower | 0.739 (0.698–0.790), 323 MiB | 0.721 (0.702–0.793), 323 MiB | 0.976 |
| source/SpiBaseTest | 0.880 (0.819–0.952), 325 MiB | 0.863 (0.820–0.931), 324 MiB | 0.981 |
| source/SpiSimpleFd8BitsTest | 0.870 (0.838–1.109), 324 MiB | 0.871 (0.839–0.993), 325 MiB | 1.001 |
| source/SpiSimpleFd16BitsTest | 0.881 (0.845–1.168), 324 MiB | 0.884 (0.851–1.138), 325 MiB | 1.003 |
| source/SpiSimpleFd32BitsTest | 0.889 (0.846–1.274), 325 MiB | 0.933 (0.855–1.209), 325 MiB | 1.049 |
| source/SpiSimpleFd64BitsTest | 0.927 (0.881–1.250), 324 MiB | 0.928 (0.878–1.057), 325 MiB | 1.001 |
| save | — | 0.807 (0.764–0.852), 436 MiB | — |
| saved/SpiBaseTest | — | 0.435 (0.399–0.466), 271 MiB | — |
| saved/SpiSimpleFd8BitsTest | — | 0.462 (0.424–0.512), 273 MiB | — |
| saved/SpiSimpleFd16BitsTest | — | 0.459 (0.427–0.504), 291 MiB | — |
| saved/SpiSimpleFd32BitsTest | — | 0.475 (0.430–0.500), 272 MiB | — |
| saved/SpiSimpleFd64BitsTest | — | 0.481 (0.448–0.492), 273 MiB | — |

## Time per transfer

- A, from source, against SpiBaseTest: SpiSimpleFd8BitsTest -2.0 ms (5 transfers), SpiSimpleFd16BitsTest 0.3 ms (5 transfers), SpiSimpleFd32BitsTest 1.86 ms (5 transfers), SpiSimpleFd64BitsTest 9.38 ms (5 transfers)
- B, from saved, against SpiBaseTest: SpiSimpleFd8BitsTest 5.3 ms (5 transfers), SpiSimpleFd16BitsTest 4.6 ms (5 transfers), SpiSimpleFd32BitsTest 7.94 ms (5 transfers), SpiSimpleFd64BitsTest 9.08 ms (5 transfers)
