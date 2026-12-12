# spi_avip: UVM workload timing

2026-12-12T10:47:08+0900. 5 timed runs of each condition after one untimed run. Load limit 1.0: exploratory, the load passed it.

- A: kirimasim 0.6.1 (commit aed223b23746), built with GNU 13.3.0
- B: kirimasim 0.6.1 (commit 703b2a1d580b), built with GNU 13.3.0
- Machine: Intel(R) Xeon(R) Processor @ 2.10GHz, 2 logical CPUs, 8 GiB, Linux-6.18.44-fc-v1607-x86_64-with-glibc2.39
- Workload: https://github.com/mbits-mirafra/spi_avip at 04d4c3ad; UVM 2020.3.1 at 78c06547

## Outcomes

Every run ended as the manifest expects.

- A refused to save the design: kirimasim: error: design cannot be represented in SIR format 1
- B refused to save the design: kirimasim: error: design cannot be represented in SIR format 1

## Times

Median (range) and median peak RSS.

| Condition | A (s) | B (s) | B/A |
| --- | --- | --- | --- |
| parse | 0.381 (0.375–0.441), 184 MiB | 0.395 (0.375–0.456), 186 MiB | 1.036 |
| lower | 1.892 (1.876–2.026), 489 MiB | 1.896 (1.889–1.950), 491 MiB | 1.002 |
| source/SpiBaseTest | 2.406 (2.251–2.507), 489 MiB | 2.298 (2.133–2.352), 491 MiB | 0.955 |
| source/SpiSimpleFd8BitsTest | 2.517 (2.461–2.692), 489 MiB | 2.266 (2.216–2.358), 491 MiB | 0.900 |
| source/SpiSimpleFd16BitsTest | 2.576 (2.548–2.751), 489 MiB | 2.272 (2.219–2.477), 491 MiB | 0.882 |
| source/SpiSimpleFd32BitsTest | 2.722 (2.684–2.799), 489 MiB | 2.281 (2.268–2.403), 491 MiB | 0.838 |
| source/SpiSimpleFd64BitsTest | 2.915 (2.881–3.008), 489 MiB | 2.267 (2.241–2.403), 491 MiB | 0.778 |

## Time per transfer

- A, from source, against SpiBaseTest: SpiSimpleFd8BitsTest 22.26 ms (5 transfers), SpiSimpleFd16BitsTest 34.02 ms (5 transfers), SpiSimpleFd32BitsTest 63.18 ms (5 transfers), SpiSimpleFd64BitsTest 101.8 ms (5 transfers)
- B, from source, against SpiBaseTest: SpiSimpleFd8BitsTest -6.5 ms (5 transfers), SpiSimpleFd16BitsTest -5.18 ms (5 transfers), SpiSimpleFd32BitsTest -3.38 ms (5 transfers), SpiSimpleFd64BitsTest -6.26 ms (5 transfers)
