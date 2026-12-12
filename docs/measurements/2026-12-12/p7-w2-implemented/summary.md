# spi_avip: UVM workload timing

2026-12-12T12:00:49+0900. 5 timed runs of each condition after one untimed run. Load limit 1.0: exploratory, the load passed it.

- A: kirimasim 0.6.1 (commit c0a5b387cb11), built with GNU 13.3.0
- B: kirimasim 0.6.1 (commit c0a5b387cb11), built with GNU 13.3.0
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
| parse | 0.419 (0.407–0.423), 184 MiB | 0.426 (0.374–0.435), 184 MiB | 1.016 |
| lower | 2.108 (1.782–2.180), 489 MiB | 2.119 (1.913–2.193), 489 MiB | 1.005 |
| source/SpiBaseTest | 2.554 (2.263–2.663), 489 MiB | 2.454 (2.191–2.527), 489 MiB | 0.961 |
| source/SpiSimpleFd8BitsTest | 2.791 (2.547–2.822), 489 MiB | 2.462 (2.157–2.511), 489 MiB | 0.882 |
| source/SpiSimpleFd16BitsTest | 2.827 (2.718–2.925), 489 MiB | 2.490 (2.393–2.578), 489 MiB | 0.881 |
| source/SpiSimpleFd32BitsTest | 2.933 (2.861–3.037), 489 MiB | 2.487 (2.413–2.820), 489 MiB | 0.848 |
| source/SpiSimpleFd64BitsTest | 3.223 (3.143–3.369), 489 MiB | 2.630 (2.550–2.673), 489 MiB | 0.816 |

## Time per transfer

- A, from source, against SpiBaseTest: SpiSimpleFd8BitsTest 47.44 ms (5 transfers), SpiSimpleFd16BitsTest 54.72 ms (5 transfers), SpiSimpleFd32BitsTest 76.0 ms (5 transfers), SpiSimpleFd64BitsTest 133.9 ms (5 transfers)
- B, from source, against SpiBaseTest: SpiSimpleFd8BitsTest 1.5 ms (5 transfers), SpiSimpleFd16BitsTest 7.16 ms (5 transfers), SpiSimpleFd32BitsTest 6.52 ms (5 transfers), SpiSimpleFd64BitsTest 35.22 ms (5 transfers)
