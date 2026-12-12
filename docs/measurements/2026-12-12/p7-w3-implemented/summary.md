# spi_avip: UVM workload timing

2026-12-12T14:38:03+0900. 5 timed runs of each condition after one untimed run. Load limit 1.0: exploratory, the load passed it.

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
| parse | 0.383 (0.368–0.505), 184 MiB | 0.397 (0.371–0.459), 186 MiB | 1.038 |
| lower | 1.927 (1.882–1.952), 489 MiB | 1.738 (1.701–1.837), 334 MiB | 0.902 |
| source/SpiBaseTest | 2.247 (2.149–2.409), 489 MiB | 2.063 (1.974–2.242), 335 MiB | 0.918 |
| source/SpiSimpleFd8BitsTest | 2.322 (2.208–2.384), 489 MiB | 2.103 (1.959–2.274), 335 MiB | 0.906 |
| source/SpiSimpleFd16BitsTest | 2.408 (2.217–2.469), 489 MiB | 2.143 (2.022–2.347), 335 MiB | 0.890 |
| source/SpiSimpleFd32BitsTest | 2.358 (2.242–2.467), 489 MiB | 2.174 (2.031–2.241), 335 MiB | 0.922 |
| source/SpiSimpleFd64BitsTest | 2.352 (2.284–2.482), 489 MiB | 2.190 (2.113–2.338), 335 MiB | 0.931 |

## Time per transfer

- A, from source, against SpiBaseTest: SpiSimpleFd8BitsTest 14.92 ms (5 transfers), SpiSimpleFd16BitsTest 32.16 ms (5 transfers), SpiSimpleFd32BitsTest 22.1 ms (5 transfers), SpiSimpleFd64BitsTest 20.96 ms (5 transfers)
- B, from source, against SpiBaseTest: SpiSimpleFd8BitsTest 8.06 ms (5 transfers), SpiSimpleFd16BitsTest 15.96 ms (5 transfers), SpiSimpleFd32BitsTest 22.14 ms (5 transfers), SpiSimpleFd64BitsTest 25.36 ms (5 transfers)
