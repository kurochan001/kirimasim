# spi_avip: UVM workload timing

2026-12-12T17:41:46+0900. 5 timed runs of each condition after one untimed run. Load limit 1.0: not passed.

- A: kirimasim 0.6.1 (commit c44065a9aaf4), built with GNU 13.3.0
- B: kirimasim 0.6.1 (commit c44065a9aaf4), built with GNU 13.3.0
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
| parse | 0.448 (0.411–0.516), 184 MiB | 0.445 (0.421–0.557), 184 MiB | 0.992 |
| lower | 1.988 (1.874–2.090), 332 MiB | 1.596 (1.520–1.629), 340 MiB | 0.803 |
| source/SpiBaseTest | 2.377 (2.153–2.686), 333 MiB | 1.904 (1.798–2.526), 341 MiB | 0.801 |
| source/SpiSimpleFd8BitsTest | 2.325 (2.264–2.477), 335 MiB | 2.035 (1.988–2.446), 341 MiB | 0.875 |

## Time per transfer

- A, from source, against SpiBaseTest: SpiSimpleFd8BitsTest -10.52 ms (5 transfers)
- B, from source, against SpiBaseTest: SpiSimpleFd8BitsTest 26.22 ms (5 transfers)
