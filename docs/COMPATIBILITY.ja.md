# 一緒に動かした版

[English](COMPATIBILITY.md) · 英語版が正本で、これはその日本語版です。食い違ったときは英語版に従います。

2027-01-01 に `main` の `3ef4fc37ed78` に合わせて更新しました。各プロジェクトが使う版は個別に選ばれます。ブランチ名はワークフローの参照先、タグやコミットは記録した入力の版を表します。記載のない組み合わせは未確認です。

## kirimasim が固定している版

| 対象 | 版 | 設定している場所 |
| --- | --- | --- |
| slang（フロントエンド） | フォーク `kurochan001/slang` のタグ `kirimasim-93c005b9-15`（`9ab65473`）。上流 `93c005b9` にパッチ 88 件 | `cmake/Dependencies.cmake`、[パッチ台帳](notes/slang-patches.ja.md) |
| kirimasim-tests（P1 ゲートの母集団） | `41085fe3432b` | `tests/gates/p1_population.txt`。`nightly.yml` が読む |
| sv-tests | `15490e95fd97` | `nightly.yml`（sv-tests ゲートとファズの種） |

## 記録した組み合わせと版の選び方

| リポジトリ | kirimasim | ほかの版 | 版の決め方 | 確かめる場所 |
| --- | --- | --- | --- | --- |
| [kirimasim-tests](https://github.com/kurochan001/kirimasim-tests) | 毎晩ビルドする最新の `main` | README に名前のあるほかのシミュレータ | Nightly は `main` に追従 | `.github/workflows/nightly.yml` |
| [kirimasim-uvm-tests](https://github.com/kurochan001/kirimasim-uvm-tests) | Nightly で `main` をビルド | 12 月 13 日から UVM 2020.3.2。[P5](notes/p5-exit.ja.md) と [SPI 測定](BENCHMARKS.ja.md#p7-g6)は 2020.3.1 | 試験群が独自に UVM を固定 | [Nightly の結果](https://github.com/kurochan001/kirimasim-uvm-tests#nightly-results) |
| [kirimasim-ams](https://github.com/kurochan001/kirimasim-ams) | CI は `v0.5.0`（`ec31382c`）、Nightly は最新の `main` | kirimaspice は CI で `60c52d5b`、Nightly で `main`。Icarus Verilog 13.0 | `ci.yml` で固定、Nightly は `main` に追従 | `.github/workflows/ci.yml` と `nightly.yml` |
| [lsi-verification-handbook](https://github.com/kurochan001/lsi-verification-handbook) | 最新の `main`、またはワークフローに渡したコミット | なし | ワークフローの入力。空なら最新の `main` | `.github/workflows/kirimasim.yml` |
| [kirimasim-regress](https://github.com/kurochan001/kirimasim-regress) | kirimasim アダプタ（その M1）を通して 0.7.1（`e7a1e0c8`） | なし | 使うリリースを FAQ で指定 | [FAQ](https://github.com/kurochan001/kirimasim-regress/blob/main/docs/FAQ.ja.md) と README のソフトウェアの表 |
| [kirimasim-fmi](https://github.com/kurochan001/kirimasim-fmi) | なし。kirimasim は動かさない | なし | なし | README |
| [kirimasim-bench](https://github.com/kurochan001/kirimasim-bench) | Ubuntu CI で kirimasim を使って Ibex を実行 | Icarus、Verilator、GCC 13.2.0 | 測定ツールが各ビルドを記録。12 月 12 日の W2 修正で期待出力を変更 | [W2](https://github.com/kurochan001/kirimasim-bench/tree/main/workloads/w2) |
| [kirimasim-unr](https://github.com/kurochan001/kirimasim-unr) | 0.6.1 以降。確認した版は 0.7.1 | 結果ファイルとカバレッジファイル | U0 で未到達点を調べ、U1 で到達する入力を再実行 | [開発状況](https://github.com/kurochan001/kirimasim-unr#development-status) |
| [kirimasim-uvm-template](https://github.com/kurochan001/kirimasim-uvm-template) | リリース 0.7.4（`52b90da9`） | UVM 2020.3.2 | 配布ファイルのチェックサムとともに固定 | `tools.lock.json` |
| [kirimasim-uvm-builder](https://github.com/kurochan001/kirimasim-uvm-builder) | CI でリリース 0.7.1 | UVM 2020.3.2 | `ci.yml` で固定 | `.github/workflows/ci.yml` |
| [kirimasim-uvm-ddr](https://github.com/kurochan001/kirimasim-uvm-ddr) | リリース 0.7.5（`632a8c0b`） | UVM 2020.3.2 | 配布ファイルのチェックサムとともに固定 | `tools.lock.json` |
| [kirimasim-vscode](https://github.com/kurochan001/kirimasim-vscode) | すべてのプリセットと回路図には 0.7.4 以降 | なし | 設定 `kirimasim.executablePath`、または `PATH` | README |

[kirimaspice](https://github.com/kurochan001/kirimaspice) は kirimasim-ams が利用します。[kirima-meta の基準版](https://github.com/kurochan001/kirima-meta/blob/main/manifest.lock.json) `2027.01.0` が固定する kirimasim は `7bcf3120` です。この基準版での統合試験の記録はありません。

## このページを最新に保つ

- 最初の表の固定を変えるコミットは、同じコミットでその行を直します。
- ほかのリポジトリが動かす kirimasim の版を変えたら、ここのその行と、冒頭の日付を直します。
- ほかのリポジトリが最初のリリースを出したら、その行にはコミットに加えてタグも書きます。
- `tools/check_compatibility.py` が、最初の表を、固定を決めている 3 つのファイルと両方の言語で照合します。lint のジョブとローカルの CI が動かし、ネットワークは読みません。2 つ目の表の行は、最後の列が名指すファイルを読んで確かめます。
