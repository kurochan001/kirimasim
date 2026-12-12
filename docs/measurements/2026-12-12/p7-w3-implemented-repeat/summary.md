# spi_avip: UVM workload timing

2026-12-12T17:10:33+0900. 5 timed runs of each condition after one untimed run. Load limit 1.0: not passed.

- A: kirimasim 0.6.1 (commit c0a5b387cb11), built with GNU 13.3.0
- B: kirimasim 0.6.1 (commit cf220d442621), built with GNU 13.3.0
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
| parse | 0.435 (0.416–0.490), 184 MiB | 0.434 (0.416–0.553), 184 MiB | 0.998 |
| lower | 2.121 (1.998–2.361), 489 MiB | 1.910 (1.866–2.112), 332 MiB | 0.900 |
| source/SpiBaseTest | 2.461 (2.345–2.528), 489 MiB | 2.292 (2.156–2.531), 333 MiB | 0.931 |
| source/SpiSimpleFd8BitsTest | 2.526 (2.472–3.453), 489 MiB | 2.303 (2.260–2.425), 333 MiB | 0.912 |
| source/SpiSimpleFd16BitsTest | 2.558 (2.467–2.739), 489 MiB | 2.370 (2.244–2.561), 333 MiB | 0.927 |
| source/SpiSimpleFd32BitsTest | 2.734 (2.456–3.349), 489 MiB | 2.477 (2.337–2.622), 333 MiB | 0.906 |
| source/SpiSimpleFd64BitsTest | 2.713 (2.497–2.844), 489 MiB | 2.421 (2.337–2.713), 333 MiB | 0.892 |

## Time per transfer

- A, from source, against SpiBaseTest: SpiSimpleFd8BitsTest 12.96 ms (5 transfers), SpiSimpleFd16BitsTest 19.34 ms (5 transfers), SpiSimpleFd32BitsTest 54.66 ms (5 transfers), SpiSimpleFd64BitsTest 50.42 ms (5 transfers)
- B, from source, against SpiBaseTest: SpiSimpleFd8BitsTest 2.1 ms (5 transfers), SpiSimpleFd16BitsTest 15.56 ms (5 transfers), SpiSimpleFd32BitsTest 36.88 ms (5 transfers), SpiSimpleFd64BitsTest 25.64 ms (5 transfers)
