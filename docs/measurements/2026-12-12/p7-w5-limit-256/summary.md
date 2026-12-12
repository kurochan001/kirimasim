# spi_avip: UVM workload timing

2026-12-12T19:58:11+0900. 5 timed runs of each condition after one untimed run. Load limit 1.0: not passed.

- A: kirimasim 0.6.1 (commit 9ca4e89c1574), built with GNU 13.3.0
- Machine: Intel(R) Xeon(R) Processor @ 2.10GHz, 2 logical CPUs, 8 GiB, Linux-6.18.44-fc-v1607-x86_64-with-glibc2.39
- Workload: https://github.com/mbits-mirafra/spi_avip at 04d4c3ad; UVM 2020.3.1 at 78c06547

## Outcomes

Every run ended as the manifest expects.


## Times

Median (range) and median peak RSS.

| Condition | A (s) |
| --- | --- |
| parse | 0.492 (0.461–0.514), 184 MiB |
| lower | 1.817 (1.605–2.280), 340 MiB |
| source/SpiBaseTest | 2.108 (1.917–3.036), 341 MiB |
| source/SpiSimpleFd8BitsTest | 2.063 (2.027–2.347), 341 MiB |
| source/SpiSimpleFd16BitsTest | 2.375 (2.313–2.522), 341 MiB |
| source/SpiSimpleFd32BitsTest | 2.221 (2.007–2.449), 341 MiB |
| source/SpiSimpleFd64BitsTest | 2.132 (2.026–2.270), 341 MiB |
| save | 1.967 (1.814–2.142), 497 MiB |
| saved/SpiBaseTest | 1.232 (1.108–1.417), 195 MiB |
| saved/SpiSimpleFd8BitsTest | 1.234 (1.156–1.864), 195 MiB |
| saved/SpiSimpleFd16BitsTest | 1.306 (1.246–1.810), 195 MiB |
| saved/SpiSimpleFd32BitsTest | 1.292 (1.213–1.518), 193 MiB |
| saved/SpiSimpleFd64BitsTest | 1.321 (1.194–1.924), 193 MiB |

## Time per transfer

- A, from saved, against SpiBaseTest: SpiSimpleFd8BitsTest 0.42 ms (5 transfers), SpiSimpleFd16BitsTest 14.74 ms (5 transfers), SpiSimpleFd32BitsTest 12.08 ms (5 transfers), SpiSimpleFd64BitsTest 17.74 ms (5 transfers)
