# spi_avip: UVM workload timing

2026-12-12T19:41:46+0900. 5 timed runs of each condition after one untimed run. Load limit 1.0: not passed.

- A: kirimasim 0.6.1 (commit 9ca4e89c1574), built with GNU 13.3.0
- B: kirimasim 0.6.1 (commit 9ca4e89c1574), built with GNU 13.3.0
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
| parse | 0.448 (0.411–0.511), 184 MiB | 0.452 (0.422–0.530), 184 MiB | 1.009 |
| lower | 1.902 (1.803–1.912), 332 MiB | 1.713 (1.438–1.772), 340 MiB | 0.901 |
| source/SpiBaseTest | 2.367 (2.083–2.477), 333 MiB | 1.927 (1.825–2.412), 339 MiB | 0.814 |
| source/SpiSimpleFd8BitsTest | 2.312 (2.070–2.650), 333 MiB | 2.039 (1.883–2.093), 341 MiB | 0.882 |
| source/SpiSimpleFd16BitsTest | 2.340 (2.277–2.554), 333 MiB | 2.083 (1.869–2.160), 341 MiB | 0.890 |
| source/SpiSimpleFd32BitsTest | 2.549 (2.258–2.788), 333 MiB | 2.128 (1.984–2.282), 341 MiB | 0.835 |
| source/SpiSimpleFd64BitsTest | 2.513 (2.307–2.722), 333 MiB | 2.134 (1.915–2.212), 341 MiB | 0.849 |

## Time per transfer

- A, from source, against SpiBaseTest: SpiSimpleFd8BitsTest -10.96 ms (5 transfers), SpiSimpleFd16BitsTest -5.44 ms (5 transfers), SpiSimpleFd32BitsTest 36.46 ms (5 transfers), SpiSimpleFd64BitsTest 29.28 ms (5 transfers)
- B, from source, against SpiBaseTest: SpiSimpleFd8BitsTest 22.5 ms (5 transfers), SpiSimpleFd16BitsTest 31.22 ms (5 transfers), SpiSimpleFd32BitsTest 40.22 ms (5 transfers), SpiSimpleFd64BitsTest 41.46 ms (5 transfers)
