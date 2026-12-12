# spi_avip: UVM workload timing

2026-12-12T13:08:18+0900. 5 timed runs of each condition after one untimed run. Load limit 1.0: not passed.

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
| parse | 0.409 (0.382–0.434), 186 MiB | 0.420 (0.393–0.426), 186 MiB | 1.028 |
| lower | 1.944 (1.919–1.984), 491 MiB | 1.841 (1.796–2.100), 334 MiB | 0.947 |
| source/SpiBaseTest | 2.326 (2.269–2.378), 491 MiB | 2.174 (2.112–2.347), 335 MiB | 0.935 |
| source/SpiSimpleFd8BitsTest | 2.374 (2.347–2.439), 491 MiB | 2.196 (2.159–2.245), 335 MiB | 0.925 |
| source/SpiSimpleFd16BitsTest | 2.395 (2.320–2.483), 491 MiB | 2.216 (2.108–2.290), 335 MiB | 0.925 |
| source/SpiSimpleFd32BitsTest | 2.396 (2.345–2.622), 491 MiB | 2.243 (2.188–2.337), 335 MiB | 0.936 |
| source/SpiSimpleFd64BitsTest | 2.397 (2.390–2.547), 490 MiB | 2.294 (2.217–2.359), 335 MiB | 0.957 |

## Time per transfer

- A, from source, against SpiBaseTest: SpiSimpleFd8BitsTest 9.64 ms (5 transfers), SpiSimpleFd16BitsTest 13.92 ms (5 transfers), SpiSimpleFd32BitsTest 13.96 ms (5 transfers), SpiSimpleFd64BitsTest 14.22 ms (5 transfers)
- B, from source, against SpiBaseTest: SpiSimpleFd8BitsTest 4.34 ms (5 transfers), SpiSimpleFd16BitsTest 8.34 ms (5 transfers), SpiSimpleFd32BitsTest 13.82 ms (5 transfers), SpiSimpleFd64BitsTest 24.0 ms (5 transfers)
