# 一緒に動かした版

[English](COMPATIBILITY.md) · 英語版が正本で、これはその日本語版です。食い違ったときは英語版に従います。

2026-12-07 にコミット `511d3692` の時点で書きました。kirimasim シリーズの各リポジトリはそれぞれの `main` で進み、いまリリースを出しているのは kirimasim だけです。このページは、結果を再現できるように、各リポジトリが最後に一緒に動かした版を並べます。ここに無い組み合わせは一緒に動かしていません。未確認として扱ってください。

## kirimasim が固定している版

| 対象 | 版 | 設定している場所 |
| --- | --- | --- |
| slang（フロントエンド） | フォーク `kurochan001/slang` のタグ `kirimasim-ee345d42-2`（`f905ac4c`）。上流 `ee345d42` にパッチ 11 件 | `cmake/Dependencies.cmake`、[パッチ台帳](notes/slang-patches.ja.md) |
| kirimasim-tests（P1 ゲートの母集団） | `41085fe3432b` | `tests/gates/p1_population.txt`。`nightly.yml` が読む |
| sv-tests | `15490e95fd97` | `nightly.yml`（sv-tests ゲートとファズの種） |

## 各リポジトリが最後に動かした版

| リポジトリ | kirimasim | ほかの版 | 版の決め方 | 確かめる場所 |
| --- | --- | --- | --- | --- |
| [kirimasim-tests](https://github.com/kurochan001/kirimasim-tests) | 毎晩ビルドする最新の `main` | README に名前のあるほかのシミュレータ | Nightly は `main` に追従 | `.github/workflows/nightly.yml` |
| [kirimasim-uvm-tests](https://github.com/kurochan001/kirimasim-uvm-tests) | ソースからの最新の全件実行は、2026-12-06 の開発版 `5fc42115`（0.5.0 の後、0.6.0 の前）。その前の実行は `f4013f2c`「Release kirimasim 0.5.0」で、タグ `v0.5.0`（`ec31382c`）の祖先 | スイートの版 `e80f62d1`。固定した UVM ライブラリ（`third_party/uvm.lock`） | 実行ごとに記録 | README の結果の表 |
| [kirimasim-ams](https://github.com/kurochan001/kirimasim-ams) | CI は `v0.5.0`（`ec31382c`）、Nightly は最新の `main` | kirimaspice は CI で `60c52d5b`、Nightly で `main`。Icarus Verilog 13.0 | `ci.yml` で固定、Nightly は `main` に追従 | `.github/workflows/ci.yml` と `nightly.yml` |
| [lsi-verification-handbook](https://github.com/kurochan001/lsi-verification-handbook) | 最新の `main`、またはワークフローに渡したコミット | なし | ワークフローの入力。空なら最新の `main` | `.github/workflows/kirimasim.yml` |
| [kirimasim-regress](https://github.com/kurochan001/kirimasim-regress) | kirimasim アダプタ（その M1）を通して最新の `main` | なし | `main` に追従 | README のシミュレータの表 |
| [kirimasim-fmi](https://github.com/kurochan001/kirimasim-fmi) | なし。kirimasim は動かさない | なし | なし | README |
| [kirimasim-bench](https://github.com/kurochan001/kirimasim-bench) | まだなし。2026-12-07 に作成し、結果はまだない | 比べるほかのシミュレータ。ロックファイルで固定 | 計測ごとに動かした版またはコミットを記録 | できたら、その `results/` フォルダ |

[kirimaspice](https://github.com/kurochan001/kirimaspice) は kirimasim に依存しません。まだリリースが無いので、kirimasim-ams の行ではコミットで示しています。

## このページを最新に保つ

- 最初の表の固定を変えるコミットは、同じコミットでその行を直します。
- ほかのリポジトリが動かす kirimasim の版を変えたら、ここのその行と、冒頭の日付を直します。
- ほかのリポジトリが最初のリリースを出したら、その行にはコミットに加えてタグも書きます。
- `tools/check_compatibility.py` が、最初の表を、固定を決めている 3 つのファイルと両方の言語で照合します。lint のジョブとローカルの CI が動かし、ネットワークは読みません。2 つ目の表の行は、最後の列が名指すファイルを読んで確かめます。
