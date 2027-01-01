# Approved open-source tools and uses for kirimasim

[日本語](OPEN_SOURCE_TOOLS.ja.md) · [README](../README.md) · [AI policy](../AI_POLICY.md)

Use the cited IEEE 1800 clause to resolve disagreements. A matching run supports a proposed expectation. A person must approve changes to existing expectations.

The table distinguishes minimum requirements (≥), pinned versions and examples of tested configurations. Use each tool only for the purpose shown.

| Tool | Approved use | Conditions and limits | Evidence |
| --- | --- | --- | --- |
| Icarus Verilog | Cross-check individual SystemVerilog tests. | Record the version in `:oracle:`. Check that the feature is supported. | [Test specification](spec/TEST_SUITE.md) |
| Verilator | Corroborate two-state behavior and measure performance. | Exclude checks that need X or Z. Keep benchmark conditions separate from language semantics. | [Test specification](spec/TEST_SUITE.md) · [Benchmarks](BENCHMARKS.md) |
| slang, Z3, libffi, libfst | Elaborate designs, solve constraints, call DPI-C functions and write waveforms. | Use the project pins and record optional backends. These components are part of the system under test. | [README](../README.md) |
| cocotb, sv-tests | Exercise the VPI interface and check language support. | Keep the selected suite, revision and exclusions with the results. | [nightly.yml](../.github/workflows/nightly.yml) |
| Python ≥ 3.12, CMake, Ninja, GoogleTest, CTest, clang-format, clang-tidy | Build the presets, run tests and check code quality. | Follow the local CI sequence and report each configuration separately. | [local_ci.py](../tools/local_ci.py) · [Development rules](../CLAUDE.md) |

## Other uses and source access

For an unlisted tool or a different use, [ask the maintainers](https://github.com/kurochan001/kirimasim/issues/new/choose) first. Include the name, version, purpose and proposed evidence. Prior use in CI does not qualify a result as an expected value.

Running a tool grants no permission to inspect or port its source. Keep GPL or LGPL source out of implementation sessions. Follow the [commercial EDA restrictions and approval process](../AI_POLICY.md).

The [P15 exception](spec/AI_POLICY.md) covers separately approved Xezim research only. It does not extend to implementers, test expectations or other tools.
