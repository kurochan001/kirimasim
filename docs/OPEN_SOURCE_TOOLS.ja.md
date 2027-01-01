# kirimasim が認めているオープンソースツールと用途

[English](OPEN_SOURCE_TOOLS.md) · [README](../README.ja.md) · [AI 開発方針](../AI_POLICY.ja.md)

判断が分かれる場合は IEEE 1800 の該当条項に従います。実行結果の一致は期待値案を裏付ける材料の一つです。既存の期待値の変更は人が承認します。

表では最低要件（≥）、固定版、動作確認例を区別します。ツールは記載した用途に限って使います。

| ツール | 認められている用途 | 利用条件と制限 | 根拠 |
| --- | --- | --- | --- |
| Icarus Verilog | SystemVerilog のテストを個別に照合します。 | 対応する機能かどうかを確認し、版を `:oracle:` に記録します。 | [テスト仕様](spec/TEST_SUITE.ja.md) |
| Verilator | 2 状態の動作を照合し、性能を測定します。 | X や Z に依存する検査は除きます。測定条件と規格上の意味を区別します。 | [テスト仕様](spec/TEST_SUITE.ja.md) · [性能測定](BENCHMARKS.ja.md) |
| slang、Z3、libffi、libfst | 設計のエラボレーション、制約求解、DPI-C 呼び出し、波形出力に使います。 | 指定の版を使い、任意のバックエンドの有無を記録します。いずれも検査対象の構成要素です。 | [README](../README.ja.md) |
| cocotb、sv-tests | VPI 連携と対応する言語機能を検査します。 | 試験群、版、除外範囲を結果に添えます。 | [nightly.yml](../.github/workflows/nightly.yml) |
| Python ≥ 3.12、CMake、Ninja、GoogleTest、CTest、clang-format、clang-tidy | プリセットごとのビルド、テスト、書式・静的検査に使います。 | ローカル CI の手順に従い、構成別に結果を報告します。 | [local_ci.py](../tools/local_ci.py) · [開発規則](../CLAUDE.ja.md) |

## 一覧にない用途とソースコードの扱い

一覧にないツールや用途は、名前、版、目的、根拠にしたい情報を添えて事前に[保守者に確認](https://github.com/kurochan001/kirimasim/issues/new/choose)してください。CI で使用した実績だけで、出力を期待値の根拠にはできません。

ツールの実行許可はソースの閲覧や移植の許可を含みません。実装担当には GPL・LGPL のソースを渡しません。[商用 EDA ツールの制限と承認手順](../AI_POLICY.ja.md)に従ってください。

[P15 の例外](spec/AI_POLICY.ja.md)は、別途承認を受けた Xezim の調査に限ります。実装担当、テストの期待値、他のツールには適用しません。
