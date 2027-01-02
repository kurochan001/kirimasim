# kirimasim

本プロジェクトの開発に AI を利用しています。人が仕様と変更の採否を判断します。[AI 開発方針](AI_POLICY.ja.md)

[English](README.md)

[ユーザーマニュアル](docs/USER_MANUAL.ja.md) · [リファレンスマニュアル](docs/REFERENCE_MANUAL.ja.md) · [文書ガイド](docs/README.ja.md) · [用語集](docs/GLOSSARY.ja.md) · [FAQ](docs/FAQ.ja.md)

[![CI](https://github.com/kurochan001/kirimasim/actions/workflows/ci.yml/badge.svg?branch=main)](https://github.com/kurochan001/kirimasim/actions/workflows/ci.yml?query=branch%3Amain)
[![Nightly](https://github.com/kurochan001/kirimasim/actions/workflows/nightly.yml/badge.svg?branch=main)](https://github.com/kurochan001/kirimasim/actions/workflows/nightly.yml?query=branch%3Amain)
[![C++23](https://img.shields.io/badge/C%2B%2B-23-00599C?logo=cplusplus&logoColor=white)](#ビルド)
[![Linux](https://img.shields.io/badge/OS-Linux-FCC624?logo=linux&logoColor=black)](#ビルド)
[![macOS](https://img.shields.io/badge/OS-macOS-000000?logo=apple&logoColor=white)](#ビルド)
[![License: Apache-2.0 WITH LLVM-exception](https://img.shields.io/badge/license-Apache--2.0%20WITH%20LLVM--exception-blue)](LICENSE)

### 商用シミュレータおよびその他の商用EDAツールの取り扱い

商用製品のライセンス契約では、リバースエンジニアリング、競合製品の開発を目的とした利用、比較・評価結果の公開などが制限されている場合があります。

本プロジェクトでは、ライセンス契約への抵触を防ぎ、開発の独立性と検証の再現性を確保するため、個々の製品のライセンス条件にかかわらず、以下の行為を禁止します。

- 本プロジェクトの開発・調査・比較・検証を目的として、商用シミュレータやその他の商用EDAツールを実行すること
- これらの製品との動作・性能・実行結果の比較
- リバースエンジニアリングや内部動作の調査
- 上記の行為を第三者に依頼すること
- これらの製品の出力や診断情報を利用・投稿すること

第三者が取得した結果や、匿名化した抜粋・要約も禁止の対象です。ファイルの添付や外部リンクによる共有も禁止します。

実装や検証の根拠には、公開された規格・仕様、自作の最小再現例、解析解、独立した参照モデル、[プロジェクトが認めたオープンソースツール](docs/OPEN_SOURCE_TOOLS.ja.md)を使用してください。

## プロジェクトの概要

kirimasim は、開発初期のオープンソース SystemVerilog シミュレータです。
既定の 4 値（0・1・X・Z）と IEEE 1800-2023 の時刻スロット全体のスケジューリングを保ち、
実用的な速さを目指します。実装に AI を使い、仕様・期待値・レビューは人が承認します。
[AI 方針](docs/spec/AI_POLICY.ja.md)を参照してください。

[最新リリース 0.7.6](https://github.com/kurochan001/kirimasim/releases/tag/v0.7.6) · [P15 と P16 が完了](#現在の状態) · [関連リポジトリと kirima-meta](#関連リポジトリ)

**0.7.6（2027-01-01）** では、シミュレーションのエラーを発生箇所ごとに確認できます。[カバレッジの集計ツール](docs/USER_MANUAL.ja.md#merge-coverage)を同梱し、64 ビットを超えるランダム変数に対応しました。[バイナリと導入手順](docs/USER_MANUAL.ja.md#ビルドとバージョンの確認)

[P7 完了記録](docs/notes/p7-exit.ja.md) · [変更履歴](CHANGELOG.ja.md) · [テスト結果](#テスト結果) · [シミュレーション速度](#シミュレーション速度)

[![P0〜P7、P15、P16 は完了しました。0.7.6 では、カバレッジの集計、発生箇所ごとのエラー報告、64 ビットを超えるランダム変数、ライブラリマップに対応しました。他のシミュレータとの UVM 速度比較は保留中です。](docs/diagrams/development-progress.ja.svg)](#現在の状態)

<details>
<summary>P2〜P6 の完了時の記録（0.6.1 まで）</summary>

**2026-11-22 に P2 が完了しました（`main` の `c8eb34ee`）。**
検証済みの設計を中間表現 SIR の形式 1 で保存し、SystemVerilog ソースを読み直さずにシミュレーションできます。
固定 1,466 設計すべてで、ソースからの実行と保存した SIR からの実行が同じ期待結果を満たしました。
P2 完了時のローカル CI は 23 項目すべて成功しました。
[保存と実行の例](#使い方) · [P2 完了時の検証](docs/notes/p2-runtime-review.ja.md#p2-完了時の検証)

**0.3.0 で P3 が完了しました。** Ibex/CoreMark の native 実行は、4 状態で Icarus の **5.73 倍**、2 状態で単一スレッド Verilator の **1.018%** に達しました。通常実行は静的アイランドを有効にした 4 状態 VM です。`--tier=native` で対応する RTL を C++ にコンパイルでき、`--disable-pass=islands` で静的アイランドを無効にできます。[P3 完了時の実測](docs/BENCHMARKS.ja.md#p3-performance-targets)

**0.4.0 で P4 が完了しました（2026-12-01 に `d7700a67` で判定）。** native 実行では、生成した C++ と VM が遅延やイベント待ちをまたいで互いを呼び出し、待機する本体の入口点はそれぞれ対応できる層で動きます。条件を満たす静的アイランドは、融合した 1 回の生成コードの呼び出しで評価し、観測者、force、VPI があるときは通常の経路で評価します。Ibex/CoreMark の native 実行は、4 状態で P4 開始時のビルドの **0.978 倍**の時間（上限 1.05 倍以内）、2 状態で単一スレッド Verilator の **1.083%** の速さでした。2 状態の目標 1.40% には届きませんでした。この目標は [0.7.3 で達成](docs/BENCHMARKS.ja.md#ibex-2026-12-26)しています。[P4 完了時の記録](docs/notes/p4-exit.ja.md)

**0.5.0 で P5 が完了しました（2026-12-05 に `7ce341c4` で判定）。** kirimasim でテストベンチが動きます。Accellera UVM 2020.3.1 のライブラリ（kirimasim-uvm-tests の短いセット 31 件が、macOS と Linux arm64 の両方の層で、シード 1 と 73 で一致）、待機するインポートタスクを含む DPI-C のインポートとエクスポート、Z3 で解く制約付きランダム化、1 つのクロックの並行アサーション、クロッキングブロックと仮想インタフェース、併合できるカバレッジファイルを持つ機能カバレッジ、cocotb 2.1.0 が使う VPI です。[P5 終了の記録](docs/notes/p5-exit.ja.md)・[P5 計画](docs/notes/p5-plan.ja.md)

**0.6.0 で P6 が完了しました（タイミング計画の最後のマイルストーン M8 の後、2026-12-06 に判定）。** kirimasim で、`trireg` ネットと `alias`、パルスの制御を含むあらゆる形のモジュールパス、負の制限を含む 12 種のタイミングチェック、モジュールパスとタイミングチェックの VPI、`$sdf_annotate` が動きます。IHP sg13g2 のセル 358 個のネットリストは、OpenSTA の SDF ファイルとタイミングチェックつきで、両方式で 20,000 サイクル RTL と一致し、Icarus 13.0 と同じチェックサムを出します。P6 の並列実行の部分は P7 に移しました。埋め込みの計画もともに移しましたが、2026-12-07 に P6 に戻しました。[受け入れの記録](docs/notes/p6-acceptance-execution.ja.md)・[P6 タイミング計画](docs/notes/p6-timing-plan.ja.md)

**P6 の埋め込みの計画が、0.6.1 で完了しました（5 つのマイルストーンが 2026-12-07 までに終了条件を満たしました）。** `kirimasim lib-create` は、設計から DPI-C のライブラリを作ります。ヘッダー、共有ライブラリと静的ライブラリ、そして SystemVerilog のホストが設計のトップの代わりにコンパイルするラッパーのモジュールです。kirimasim と Verilator 5.054 がホストとしてライブラリを動かし、各インスタンスは波形をそれぞれ自分のファイルに書きます。Ibex の CoreMark では、Verilator の中のライブラリは、同じ実行層の kirimasim の直接の実行との差が 0.4 秒以内です。[埋め込みの計画](docs/notes/p6-embedding-plan.ja.md)・[Ibex を含む M4 の記録](docs/notes/p6-embedding-m4-execution.ja.md)

</details>

フロントエンドは [slang](https://github.com/MikePopoloski/slang) のパーサとエラボレータを使います。
固定したフォークの修正 88 件と上流への報告状況は[パッチ台帳](docs/notes/slang-patches.ja.md)にあります。

Xは不定、Zは高インピーダンスを表し、4値の`logic`と2値の`bit`の違いは[値の用語説明](docs/GLOSSARY.ja.md#four-state)で確認できます。

kirimasim は、きちんとした規格がある言語のシミュレータの開発が AI でどこまでできるかを試したい、
という個人的な興味から、2026 年 10 月に開発を始めました。
UVM の参照実装をそのまま動かすこと、実用的な速さ、言語の仕組みごとの体系的な検証を目指しています。
開発の動機と AI を使った開発の方針は[開発の背景（Qiita）](https://qiita.com/sukimaengineer/items/c7c3db97258b201fb169)にまとめています。

## 関連リポジトリ

[kirima-meta](https://github.com/kurochan001/kirima-meta/blob/main/README.ja.md) は、kirimasim を含む 22 リポジトリの版をまとめて管理します。
kirimasim 単体を使う場合は、このリポジトリの[ビルド手順](#ビルド)から始められます。

記録された版の組み合わせを再現するには、kirima-meta のルートで `python3 scripts/meta.py sync --locked --ref kirimasim-riscv-soc=origin/main` を実行します。
[基準構成 `2027.01.0`](https://github.com/kurochan001/kirima-meta/blob/4bb1ab3535e875f4c36bc4b27648167046c77111/manifest.lock.json) は、そのうち 21 リポジトリの版を記録しています。結合検証はこれからです。2027-01-02 に加わった kirimasim-riscv-soc は次の基準構成で収録されるため、`--ref` で `main` の最新版を取得します。
各リポジトリの段階と、受け渡すファイルの形式は [kirima-meta の一覧](https://github.com/kurochan001/kirima-meta/blob/main/docs/repositories.md)にあります。
実際に組み合わせてテストした版は[互換表](docs/COMPATIBILITY.ja.md)にまとめています。

![青緑の枠は kirima-meta が管理する 22 リポジトリです。中央の kirimasim は slang のフォークをフロントエンドに使い、kirima-lint は同じフォークで RTL とテストベンチを検査します。テスト、RTL 例、性能測定と kirimasim-regress は kirimasim を実行し、kirima-uvm は kirimasim-uvm-tests で公式版と比べます。右では、kirimasim-formal-tests が 2 つのフォーマル検査器を共通の期待値と照合して反例を kirimasim で再生し、kirimasim-unr は 2 つの検査器を使い、kirimasim の結果ファイルとカバレッジを読みます。kirima-db は実行、回帰、フォーマル検証、kirimasim-unr の結果を保存します。下では、kirimasim が VPI で kirimasim-ams を読み込み、kirimasim-ams が kirimaspice の C API を呼びます。FMI 連携は計画中です。kirimasim-vscode と kirimasim-uvm-builder は kirimasim-uvm-template で案件を作ります。kirimasim-uvm-ddr もこのテンプレートから作りました。その隣の kirimasim-riscv-soc は、テンプレートを使わずに、RISC-V の SoC で FreeRTOS、xv6、Linux を kirimasim 上で動かします。上流の slang と InFormal は枠外です。](docs/diagrams/related-repositories.ja.svg)

| リポジトリ | 内容 | kirimasim との関係 |
| --- | --- | --- |
| [kirima-meta](https://github.com/kurochan001/kirima-meta) | [管理対象のリポジトリ](https://github.com/kurochan001/kirima-meta/blob/main/manifest.toml)を同期し、依存順にビルドします | kirimasim と関連リポジトリのコードや文書を横断して、読み取り専用でレビューできます |
| [kurochan001/slang](https://github.com/kurochan001/slang) | SystemVerilog コンパイラ [slang](https://github.com/MikePopoloski/slang) のフォークです | kirimasim は、このフォークの固定したタグからフロントエンドを作ります。各修正の内容と上流への報告状況を記録しています（[台帳](docs/notes/slang-patches.ja.md)） |
| [kirimasim-tests](https://github.com/kurochan001/kirimasim-tests) | シミュレータ向けの IEEE 1800-2023 の適合テストです | 基本的な言語機能のテストです。夜間ジョブが、固定したコミットを実行します |
| [kirimasim-uvm-tests](https://github.com/kurochan001/kirimasim-uvm-tests) | シミュレータ向けの IEEE 1800.2-2020（UVM）の適合テストです | P5 完了時は UVM 2020.3.1 で短い試験群を実行しました。現在の試験群は [2020.3.2](docs/COMPATIBILITY.ja.md) に固定しています。 |
| [lsi-verification-handbook](https://github.com/kurochan001/lsi-verification-handbook) | 仕様からサインオフまでの LSI 検証の手引きで、動かせる RTL の例が付いています | その例で、より実用的な検証に kirimasim が使えるかを確かめます |
| [kirimasim-regress](https://github.com/kurochan001/kirimasim-regress) | 検証計画に沿って回帰テストを実行し、Excel の報告書を作ります | kirimasim の `--result=<file>` が出力する [JSON の結果ファイル](docs/spec/CLI.ja.md#28-結果ファイル2026-11-29-に承認)（P10 M1）を読みます |
| [kirimasim-unr](https://github.com/kurochan001/kirimasim-unr) | 名前付き `cover property` の未達点について、到達例を探索・再生し、到達不能の証明書を検査します。行・分岐・レジスタのトグルの解析には手書きの対応表を使います | `--result` と `--coverage` の出力を読み、到達例を元の設計で再生します。未決着の点は区別し、除外は自動適用しません |
| [kirimasim-ams](https://github.com/kurochan001/kirimasim-ams) | デジタルシミュレータと kirimaspice の過渡解析セッションをつなぐ、デジタル・アナログ混在シミュレーションの VPI ブリッジです。各 D/A 入力を SystemVerilog の信号で駆動し、各 A/D の結果を変数で受け取ります | kirimasim が `--vpi` で読み込みます。kirimasim の VPI ヘッダでビルドします。同じプラグインが Icarus Verilog 13.0 でも動きます |
| [kirimaspice](https://github.com/kurochan001/kirimaspice) | 姉妹プロジェクトの、オープンソースの SPICE 回路シミュレータです | kirimasim-ams がその C API を呼びます |
| [kirimasim-fmi](https://github.com/kurochan001/kirimasim-fmi) | Python で書かれた FMI 3 の連成シミュレーションのマスターです。FMI 3 の Co-Simulation の FMU を一緒に進め、イベントには早期の戻りとロールバックで対応します。M0 の段階で、いまはモックのバックエンドだけを動かします | 直接ではありません。kirimasim-ams が作る予定の FMU（kirimasim-ams の M14〜M16）を、ほかのツールが作った FMU とともに実行する予定です |
| [kirimasim-bench](https://github.com/kurochan001/kirimasim-bench) | 同じ設計で各シミュレータの速度とメモリ使用量を測ります | Ubuntu の CI で Ibex の出力が kirimasim、Icarus Verilog、Verilator で一致しました。これまでの速度比較は[性能測定](docs/BENCHMARKS.ja.md)にあります |

静的検査、フォーマル検証、結果の保存、VS Code、UVM、RISC-V の SoC の 11 リポジトリも、`kirima-meta` の管理対象です。

| リポジトリ | 役割 |
| --- | --- |
| [kirima-lint](https://github.com/kurochan001/kirima-lint) | RTL とテストベンチから、書いた人の意図と違う動作になりそうな記述を、シミュレーションの前に見つけます。slang のフォークを使っています。 |
| [kirimasim-formal](https://github.com/kurochan001/kirimasim-formal) | InFormal のフォークです。同期 RTL の `assert` と `cover` を指定した深さまで検査します。 |
| [kirimasim-formal-native](https://github.com/kurochan001/kirimasim-formal-native) | slang と Z3 を使う独自の有界モデル検査器です。 |
| [kirimasim-formal-tests](https://github.com/kurochan001/kirimasim-formal-tests) | 2 つの検査器を共通の期待値と照合し、反例を kirimasim で再生します。 |
| [kirima-db](https://github.com/kurochan001/kirima-db) | 保存済みの実行、回帰テスト、フォーマル検証、kirimasim-unr の結果を `.ksdb` のデータベースに集め、不合格の原因調査に使います。 |
| [kirimasim-vscode](https://github.com/kurochan001/kirimasim-vscode) | VS Code の拡張機能で、V0〜V2 は受け入れ済みです。シミュレーションとフォーマル検証を実行し、保存済みのシミュレーション、フォーマル検証、カバレッジ、UNR、回帰テストの結果を表示し、波形を Surfer で開けます。統合デバッグ（P14）の最初の部分として、[モジュール単位の回路図](docs/notes/p14-m1-measurements.ja.md)も描けます。 |
| [kirimasim-uvm-template](https://github.com/kurochan001/kirimasim-uvm-template) | kirimasim と周辺ツールを使い、SoC のブロック検証を検証計画からサインオフまで扱う UVM 検証環境のテンプレートです。題材の小さな DMA エンジンの検証環境が、固定した kirimasim 0.7.4 で動きます。現在はプレリリースの 0.0.0 です。 |
| [kirimasim-uvm-builder](https://github.com/kurochan001/kirimasim-uvm-builder) | ブラウザだけで UVM 案件のキットを作る、オフラインのページです。RTL の例、自己検査する UVM テスト、VS Code のタスクと実行手順を ZIP にまとめます。kirimasim-uvm-template で案件を作り、CI では kirimasim 0.7.1 のリリースを使います。 |
| [kirimasim-uvm-ddr](https://github.com/kurochan001/kirimasim-uvm-ddr) | AXI4 ポートを持つ DDR4 メモリコントローラの UVM 検証環境です。実務に近い使い方で kirimasim のツールに足りないものを探すために、kirimasim-uvm-template から作りました。固定した kirimasim 0.7.5 で開発中です。 |
| [kirimasim-riscv-soc](https://github.com/kurochan001/kirimasim-riscv-soc) | RISC-V の SoC で OS を kirimasim 上で動かし、CPU と OS の規模でツールを試すサンプルです。Ibex（RV32）で FreeRTOS、CVA6（RV64）で xv6 と Linux を扱います。FreeRTOS のタスクは動作し、xv6 はカーネルの起動メッセージまで、Linux はカーネルの先頭命令まで確認済みです。xv6 と Linux のシェルの応答は未確認です。 |
| [kirima-uvm](https://github.com/kurochan001/kirima-uvm) | Accellera UVM 2020.3.2 をもとに、IEEE 1800.2-2020 への準拠とシミュレーションの高速化を目指す SystemVerilog の UVM ライブラリです。公式版と同じ動作の互換モードと、規格に合わせる修正モードがあり、修正を進めています。リリースはまだありません。 |

<a id="段階"></a>

## フェーズ

フェーズは開発目標の区分、実行の層（tier）は設計を動かす方式であり、P1が第1層、P3が第2層となる関係は[用語集](docs/GLOSSARY.ja.md#execution-tier)で確認できます。

<a id="p1-完了時の範囲とその後の課題"></a>
<a id="p1-の合格条件"></a>
<a id="p1-の完了条件"></a>
<a id="完了条件ごとの進捗"></a>

| フェーズ | 目的 | 状態 |
| --- | --- | --- |
| P0 | ビルド・CI・仕様・テストの土台 | 完了 |
| P1 | フロントエンド、共有カーネル、第 1 実行層。[対象範囲と完了条件](docs/spec/P1_SCOPE.ja.md) | 2026-11-15 に `241e6aaf` で完了。[Icarus 13.0 との比較と判定結果](docs/notes/p1-m8-report.ja.md) |
| P2 | SIR v1 と runtime 境界の確定 | 2026-11-22 完了。[終了時の検証結果](docs/notes/p2-runtime-review.ja.md#p2-完了時の検証) |
| P3 | 第 2 層の C++ 生成と現実的な RTL 性能目標の達成 | 0.3.0 で完了。[完了時の実測](docs/BENCHMARKS.ja.md#p3-performance-targets) |
| P4 | 待機をまたぐ VM・生成 C++ 呼び出し、中間信号の観測、静的アイランドの融合評価と直接の読み書き | 0.4.0 で完了。[完了時の記録](docs/notes/p4-exit.ja.md)。Ibex の 2 値の速度目標は、[P15](docs/notes/p15-exit.ja.md) の途中の 0.7.3 で達成しました。P8 に向けた準備を提案中（[4a、4b](docs/notes/p8-preparation.ja.md#p4)） |
| P5 | UVM の最小実行から DPI-C、制約付きランダム化、並行 SVA、機能カバレッジ、残り VPI までを段階的に追加 | 0.5.0 で完了。[終了の記録](docs/notes/p5-exit.ja.md)に、後回しにした形も載せた。[TEST_SUITE](docs/spec/TEST_SUITE.ja.md) の 145 件は P7 以降に人が規格と照合する。P8 に向けた準備を提案中（cocotb を含む [5a〜5e](docs/notes/p8-preparation.ja.md#p5)） |
| P6 | スイッチレベルのモデル化、タイミング、埋め込み | [タイミングと SDF](docs/notes/p6-timing-plan.ja.md) は 0.6.0 で完了し、[ネットリストの受入試験](docs/notes/p6-acceptance-execution.ja.md)は両層で合格しました。[埋め込み](docs/notes/p6-embedding-plan.ja.md)は 0.6.1 で `lib-create` と[インスタンス別の波形出力](docs/notes/p6-embedding-m4-execution.ja.md)に対応しました。 |
| P7 | テストベンチの高速化、RTL 性能の確認、並列実行の評価 | 0.7.0 で完了。[UVM W1〜W5](docs/notes/p7-uvm-baseline.ja.md)、[並列実行 M0〜M5](docs/notes/p6-parallel-execution-plan.ja.md#実装)、[完了記録](docs/notes/p7-exit.ja.md)。外部との UVM 速度比較は保留。 |
| P8 | デザイン照会：デザインの階層構造や任意のインスタンスに関する情報を、シミュレーションせずに `kirimasim inspect` の JSON、保存したデザインデータベース、VPI 静的オブジェクト、Python ライブラリで読む | [計画](docs/notes/p8-design-introspection-plan.ja.md)を承認。M1 の [`kirimasim inspect`](docs/spec/INTROSPECTION_SPEC.ja.md) は実装済み。設計データベースの保存は M1b で提案予定 |
| P9 | Python からのシミュレーションの制御：一時停止と再開、指定した時刻までの実行、値の読み書き、force と release、ブレークポイント。ソケット上の制御プロトコルと、スクリプトにも Python の対話モードにも使える Python ライブラリで行い、インタプリタは組み込まない | 提案、未承認（[計画](docs/notes/p9-simulation-control-plan.ja.md)）。P8 のシミュレーション中のアクセスを引き継ぐ |
| P10 | 回帰テストのツールのための、機械が読める安定した出力：実行ごとの結果ファイル、まとめ方の規則付きのカバレッジの JSON、デザインの指紋。検証計画の並列実行と Excel の報告書は姉妹プロジェクト [kirimasim-regress](https://github.com/kurochan001/kirimasim-regress) で行う | M1 は 0.4.0 からリリースに入っています。`--result=<file>` と `--fail-on-error` が使えます（[結果ファイルの仕様](docs/spec/CLI.ja.md)）。M2a で `kirimasim.coverage/1` にコードカバレッジの計測点を追加。M2b は P5.5 とともに入った。M3 は提案中（[計画](docs/notes/p10-regression-outputs-plan.ja.md)） |
| P11 | 回帰テストのトリアージのためのチェックポイント：シミュレーションの保存と復元、プロセス内の高速なスナップショット、force・plusarg・種を変えた 1 つの状態からの分岐、2 つの実行が最初に食い違う位置を見つけるスロットごとの状態のダイジェスト。トリアージの作業の流れは [kirimasim-regress](https://github.com/kurochan001/kirimasim-regress) で行う | 提案、未承認（[計画](docs/notes/p11-checkpoint-triage-plan.ja.md)）。P9 の止まれる位置の上に作る |
| P12 | デザインのコードカバレッジ：行と分岐、トグル、式、FSM の状態と遷移。インスタンスごとに数え、評価順の設定ごとに各実行層で回数をそろえ、機能カバレッジ（P5.5、P10 M2）と同じカバレッジのファイルに書く。目標、除外、まとめ、報告書は [kirimasim-regress](https://github.com/kurochan001/kirimasim-regress) で行う | 0.6.2 に [M1〜M3](docs/notes/p12-code-coverage-plan.ja.md) を収録しました。行と分岐の計数は[照合 98 件](docs/measurements/2026-12-13/p12-m2/summary.ja.md)すべてに合格し、トグルは安定したタイムスロット間のビット遷移を数えます。0.7.1 では[論理式の各項（M4）と FSM の状態・遷移（M5）](docs/USER_MANUAL.ja.md#code-coverage)も計測できます。 |
| P13 | 波形ビューア Surfer との連携：Surfer が使う読み込みライブラリで VCD と FST を確かめ、その制御プロトコル（WCP）の Python クライアントで、選んだ時刻と信号で波形を開き、P9 で一時停止した実行にビューアを追従させ、CXXRTL デバッグサーバープロトコルへのブリッジでライブ表示する。kirimasim は Surfer のものを何もリンクせず、ビューアを必要としない。[kirimasim-regress](https://github.com/kurochan001/kirimasim-regress) はトリアージで失敗を Surfer で開く | 2026-11-30 に承認、未着手（[計画](docs/notes/p13-waveform-viewer-plan.ja.md)）。順序：M1 は P8 M1 の直後、M2 は P8 M3 の後、M3 は P9 M5 の後、M4 は M3 の後 |
| P14 | 回路図、トレース、VS Code での統合デバッグ表示：SIR から作り、elkjs で配置し、VS Code の拡張機能で描く回路図。ドライバとロード、ファンインとファンアウトのコーン。波形や一時停止した実行の値を回路図とソースに注釈する。エディタ、回路図、Surfer の間の WCP によるクロスプロービング | 2026-12-23 に承認（[計画](docs/notes/p14-integrated-debug-plan.ja.md)）。M0 の試作は測定済み（[結果](docs/notes/p14-m0-measurements.ja.md)）。M1（モジュール単位の回路図）は 2026-12-26 に完了（[結果](docs/notes/p14-m1-measurements.ja.md)） |
| P15 | イベント処理を減らした同期 RTL の実行：クロック付きメンバーを含む広い融合領域とメンバーをまたぐ NBA の区間、領域外のものが途中で動くことも観測することもないところでのクロック端ごとに 1 回のカーネルの入口、小さな生成本体、活動範囲のまとめての評価。どれも結果は参照アルゴリズムと等しく、イベント経路を戻り先とする。Ibex で Verilator との差を詰めることを目指す | 0.7.4 で**完了**しました（2026-12-26 に判定。[終了記録](docs/notes/p15-exit.ja.md)、[計画](docs/notes/p15-fewer-events-plan.ja.md)）。ネイティブ実行のホスト命令数は、0.7.3 より Ibex で 74%、CVA6 で 79%、小さな 28 回路で 56% 減りました。各段階は[速くするためにしたこと](docs/SPEEDUPS.ja.md)で説明しています |
| P16 | 複数クロックのアサーションと言語の残り：どのクロッキングイベントでも動く並行プロパティと標本履歴（`$past` のゲート式を含む）、手続きの中のアサーション、`expect` と推論されるクロッキングの関数、どのスコープでも使える `let`、値として使うイベントと `wait_order`、チェッカー、複数クロックのシーケンスとプロパティとグローバルクロッキング、非同期の打ち切りと再帰プロパティ、残りの `randsequence` の形と `shuffle` | 0.7.4 で**完了**しました（2026-12-24 に判定。本数と費用を載せた[終了記録](docs/notes/p16-exit.ja.md)、[計画](docs/notes/p16-assertions-language-plan.ja.md)）。0.7.1 と 0.7.2 には [M2](docs/notes/p16-m2-proposal.ja.md)、[M7](docs/notes/p16-m7-proposal.ja.md) と M1 の一部が入っています。0.7.4 で、[どのクロッキングイベントでも動くプロパティ](docs/P1_FEATURES.ja.md#並行プロパティのクロック)、[複数クロックのプロパティ](docs/P1_FEATURES.ja.md#複数のクロック)、[手続きの中のアサーションと `expect`](docs/P1_FEATURES.ja.md#手続きが始めるアサーション)、[チェッカー](docs/P1_FEATURES.ja.md#チェッカー)、[`accept_on` と再帰プロパティ](docs/P1_FEATURES.ja.md#エッジの間の打ち切り再帰シーケンスの結果)が加わります |
| P17 | 配列・構造体の全体と、配列のメソッド：`map`、どの `with` 句でも使える `item.index`、連想配列の検索メソッド、アンパック配列の連結、代入先としての代入パターン、アンパック構造体と動的配列のビットストリームキャスト、配列の全体の比較 | 2026-12-19 に承認（[計画](docs/notes/unsupported-reduction-plan.ja.md)）。配列のメソッドの M1（[結果](docs/notes/p17-m1-proposal.ja.md#結果2026-12-20)）、アンパック配列の連結の M2（[結果](docs/notes/p17-m2-proposal.ja.md#結果2026-12-20)）、代入先としての代入パターンの M3（[結果](docs/notes/p17-m3-proposal.ja.md#結果2026-12-20)）、ビットストリームキャストの M4（[結果](docs/notes/p17-m4-proposal.ja.md#結果2026-12-20)）、どこにある配列・構造体の全体も扱う M5（[結果](docs/notes/p17-m5-proposal.ja.md#結果2026-12-20)）がすべて完了。P16 の M2・M7 の後、P16 の残りより前に進めた。承認の時点では、kirimasim-tests の 1,083 本が最初にこれらの形で止まっていた。完了の記録はまだない |
| P18 | テストベンチの native 実行：クラス中心のテストベンチでよく動くメソッド・関数・タスクを、VM と同じ結果のまま、生成した C++ で動かす（[提案書](docs/notes/native-testbench-proposal.ja.md)） | 5 本の長いテストベンチを測る M0 は完了（2026-12-27）。どれもインタプリタの時間が半分に届かなかったため、先にカーネルとインタプリタを速くした（クラスで組んだテストベンチで 1.8 倍、covergroup で最大 30 倍）。[結果](docs/notes/native-testbench-m0-measurements.ja.md)は、コード生成より先に、これを続けることを勧めている。2026-12-28 に、メンテナーが M1 をまだ始めないと決めた。M1 以降は未承認 |
| P19 | [SIMD による高速化](docs/notes/p19-simd-plan.ja.md)。C++26 移行と独立に、単一信号内の演算と変化検出を調べます | 提案段階。M0 で VM と native を別々に測ります。複数インスタンスの一括評価は別途検討します |

仮想インターフェースの対応範囲は [SIR_SPEC](docs/spec/SIR_SPEC.ja.md) に記載しています。
P5 が後回しにした形は、[P5 の終了記録](docs/notes/p5-exit.ja.md#後回しにしたもの)にあります。
波形ビューア Surfer との連携（P13）、VS Code での統合デバッグ表示（P14）は計画が承認済みです。
VHDL とアナログ・混合信号の実行は現在の言語対象外です。

DPI-C 関数の import は、両方の実行方式でスカラー、packed 引数、固定長配列を渡せます。DPI-C の import では、固定長の unpacked 配列を仮引数に指定すると C に先頭要素のポインターを渡し、open array なら `svOpenArrayHandle` を渡します。macOS と Linux で、open array の 20 の設計（次元 1〜4 × 要素の種類 5 つ）を、両方の実行方式で、ソースからと保存した SIR からそれぞれ動かして確かめました。新しい検証には UVM 2020.3.2 を使います。`--uvm-dpi` でコマンドライン取得、正規表現、HDL 信号の読み書きと force・release を有効にできます。[リファレンスマニュアル](docs/REFERENCE_MANUAL.ja.md#dpi-scalar-imports)

中断を伴わない DPI-C タスクは、packed データと open array を渡し、出力を SV に書き戻せます。cocotb 2.1.0 ではクロック、リセット、メモリ、パラメータ、force・release を検証しました。macOS と Linux でそれぞれ60回実行し、Icarus 13.0 と同じ値・時刻を観測しました。[検証記録](docs/notes/p5-uvm-bringup.ja.md#foreign-integration)

DPI-C の関数 export により、C から現在の SV スコープにある関数を呼び、スカラーや packed 引数の結果を受け取れます。制約付きランダム化では、有効な制約ブロックの `solve before` を適用し、循環順序を診断します。 [検証記録](docs/notes/p5-uvm-bringup.ja.md#exports-and-ordering)

C の `context` インポートタスクから、エクスポートした SV タスクを呼び出せます。macOS arm64 と Linux x86-64・arm64 では、SV 側で遅延、イベント制御、`wait` による待機が可能です。SV タスクが戻ると C 側の処理が再開します。[DPI-C の対応範囲](docs/REFERENCE_MANUAL.ja.md#dpi-scalar-imports)

機能カバレッジでは `wildcard bins`、`ignore_bins`、`illegal_bins` に対応し、除外後に空になったビンを達成率の分母から外します。 [検証記録](docs/notes/p5-uvm-bringup.ja.md#coverage-and-export-tasks)

## 現在の状態

<a id="状況2026-11-01"></a>

**0.7.0 で P7 が完了しました。** 2026-12-14 に保守者が [UVM 高速化の 5 項目](docs/notes/p7-uvm-baseline.ja.md)を完了と判定しました。W1 で段階別の計測ツールを追加し、W2 で VM がヒープを回収するタイミングを変更しました。W3 で 1 回の VM 実行内でのみ使う解析表の設計ダイジェストの計算を省き、W4 でサブルーチンの書き込み範囲の解析を高速化しました。W5 で保存 SIR のテキストとリストの記憶域の上限をそれぞれ 256 MiB に引き上げ、`spi_avip` の全 5 試験を[保存した SIR から実行](#シミュレーション速度)できるようになりました。標準出力はソースからの実行と一致しました。

[完了時の測定](docs/measurements/2026-12-19/p7-exit/README.ja.md)では UVM 2020.3.2 で SPI の全 10 条件が時間基準を満たしました。[名前表の試験](tests/context/run_name_table.py)では、固定 25 回路と Ibex の全 1,872 宣言が両モードで見つかりました。測定開始時に `bug` ラベルの未解決 Issue は [#286](https://github.com/kurochan001/kirimasim/issues/286) と [#287](https://github.com/kurochan001/kirimasim/issues/287) の 2 件でした。どちらも 0.7.1 で直しました。

[他のシミュレータとの UVM 速度比較](docs/measurements/2026-12-19/p7-exit/README.ja.md#外部との速度比較は保留)は保留中です。Verilator 5.054 は SPI のシーケンス参照 2 か所を受け付けませんでした。Xezim 0.11.7 dev ではスコアボードの結果は一致しましたが、4 種類の転送幅すべてでデータが異なりました。

**0.7.6 の変更**（[変更履歴](CHANGELOG.ja.md)）

- 結果ファイルの `error_places` で、最大 100 か所のエラーについて、各箇所の最初のメッセージ、時刻、報告回数を確認できます。
- 同じ設計を複数回実行した結果から[カバレッジを集計](docs/USER_MANUAL.ja.md#merge-coverage)できます。両方の配布物に `merge_coverage.py` を同梱しました。
- `std::randomize` に配列、キュー、非パック構造体、クラスハンドルを渡せます。[テストベンチの高速化](docs/SPEEDUPS.ja.md#075-から-076-へ)も参照してください。
- **更新時の注意**　`` `include "file" `` は作業ディレクトリ、`+incdir+` や `-I` の指定順、読み込み元ファイルのディレクトリの順に探索します。別モジュールで定義したメソッドを modport に取り込むには、`modport m(import task send(input int n));` のように完全なプロトタイプを書いてください。

**0.7.5 の変更**

- **ランダム化**　制約のかかるランダムなビットが 16 を超える `randomize()` は、普通の制約で、命令数が [100 分の 1 から 1,600 分の 1](docs/SPEEDUPS.ja.md#ランダムな値) になりました。同じシードでの値は変わりません。制約から関数を呼び、配列を使えます。配列と構造体もランダムにできます。
- **アサーション**　[プロパティのクロック](docs/P1_FEATURES.ja.md#並行プロパティのクロック)に、どのイベント制御でも書けます。プロパティの中で、キューや連想配列の要素を読み、実行時に決まる添字で選び、状態を保持しない関数を呼べます。
- **言語**　`ref` ポート、インターフェースの `extern` タスク、`process::suspend()`、ストリームの中のオブジェクト、クラスのハンドルのイベント制御、配列を要素に持つ連想配列、待ちを含む文の前の `@*`。
- **covergroup と DPI-C**　基底クラスの covergroup を拡張でき、ブロックの始まりと終わりでサンプルを取れます。DPI-C には、構造体と文字列の配列を渡せます。
- **VPI**　すべてのオブジェクトの属性、ユーザー定義プリミティブの定義、`ref` ポート、DPI-C のルーチンの宣言、インスタンスの既定のネット型と構成を読めます。
- **更新するとき**は、次の動作に頼ったコードを確認してください。波形と VPI で、列挙型の範囲が基底の型と同じになります。オブジェクトの浅いコピーでは、埋め込みの covergroup が null です。null の covergroup のハンドルを使うと、終了コード 2 で終わります。幅の違う符号付きと符号なしのオペランドが混ざる制約は、式の規則どおりに計算するので、シードによっては値が変わります。

**0.7.4 の変更**

- **速度**　`--tier=native` のホスト命令数が、0.7.3 より Ibex で 74%、CVA6 で 79%、小さな 28 回路の幾何平均で 56% 減りました。[したことと、自分の設計が速くなるか](docs/SPEEDUPS.ja.md)。設計ごとの最初のネイティブビルドは、前より長くかかります。パス遅延のあるネットリストは、どちらの実行層でも大幅に速くなりました。
- **アサーション**　[任意のクロッキングイベント](docs/P1_FEATURES.ja.md#並行プロパティのクロック)と[複数のクロック](docs/P1_FEATURES.ja.md#複数のクロック)で動きます。手続きの中、`expect`、[チェッカー](docs/P1_FEATURES.ja.md#チェッカー)でも使え、`accept_on`、再帰、グローバルクロックにも対応しました。
- **言語**　パターンマッチングを含むタグ付き共用体、アンパック共用体、複数の信号をまとめたポート、ユーザー定義のネット型、`interconnect`、`std::weak_reference`、型を指定しないメールボックス、配列の範囲のストリーミング。
- **システムタスク**　`$dumpports` とその仲間、PLA のタスク、確率的キュー、`$coverage_control` と、コードカバレッジを読み出し、保存し、まとめる関数。
- **VPI**　設計の文、型、クラス、制約、アサーション、接続、スレッドをたどれます。文とアサーションのコールバックも受け取れます。
- **更新するとき**は、VPI アプリケーションを確認してください。インターフェースのインスタンスは `vpiModule` ではなく `vpiInterface`、パック構造体は `vpiStructVar` になり、`cbForce` のコールバックの `obj` は文を指します。パックされたタグ付き共用体で、タグが示していないメンバーを読むと、実行を終えます。`unique` と `priority` の違反は、1 つのタイムステップで 2 回報告していたものが 1 回になることがあります。

**0.7.3 の変更**

- macOS のアーカイブの実行ファイルを、[ThinLTO と実行の記録](docs/notes/release-pgo-proposal.ja.md)で最適化しました。28 のベンチマーク回路でホストの命令数が 7% から 24% 減ります。Ibex の CoreMark では、`--tier=native` で 9%、VM で 14% 減ります。
- `-G<名前>=<値>` で、最上位モジュールのパラメータをコマンドラインから上書きできます。
- `obj.randomize(a, b)` で、名指したプロパティだけをランダム化できます。`randc` のプロパティは 16 ビットまで使えます。
- 連想配列で、`default` を含む代入パターンと `%p` での表示を使えます。
- `--state=2` で、`$isunknown`、`===`、`case` が確定した値を x や z と取り違えなくなりました。

**0.7.2 の変更**

- `--tier=native` では、静的アイランドの `always_comb`、`always @*`、継続的代入を、まとめて生成した関数で実行します。[Ibex の CoreMark](#シミュレーション速度) で、ホストの命令数が 0.7.1 より 35% 減りました。設計の最初のネイティブビルドは長くなり、CVA6 では 16.7 秒から 24.0 秒になりました。
- 更新時には、競合のある設計を確認してください。`always @*` を静的アイランドの中で実行するようになり、同じ時刻の途中の値が変わることがあります。
- VPI アプリケーションから、配列の読み書き、コールバックとシステムタスクの登録の照会、`$fopen` とのマルチチャネルファイルの共有ができます。
- DPI-C のインポートで、固定長の unpacked 仮引数を使えます。動的配列とキューも渡せます。
- 並行アサーションで、実行時の選択と固定長配列をサンプリングし、整数を返す純粋な関数を呼べます。
- アーカイブに、[kirimasim-unr](https://github.com/kurochan001/kirimasim-unr) の対応表を作る `unr-targets` を加えました。

**0.7.1 の変更**（[変更履歴](CHANGELOG.ja.md)）

- `--code-coverage=expression,fsm` で[論理式の項と FSM の状態・遷移](docs/USER_MANUAL.ja.md#code-coverage)を計測できます。ソースの相対パスの基準は `--coverage-root` で指定します。
- `$past` のゲート式、クロッキングイベントのリスト、整数式をサンプリングするクロッキング入力に対応しました。並行プロパティは引き続き単一クロックに限ります。
- オブジェクトの数値プロパティにノンブロッキング代入ができます。キューや動的配列が持つ固定長配列の要素を参照渡しできるようになりました。
- [DPI での時刻照会](docs/REFERENCE_MANUAL.ja.md#dpi-scalar-imports)と [VPI での参照先の比較](docs/REFERENCE_MANUAL.ja.md#vpi-でスコープを走査する)に対応しました。
- 更新時には `std::randomize` の呼び出しを確認してください。規格外の引数は既定でエラーになります。

**0.7.0 の変更**（[変更履歴](CHANGELOG.ja.md)）

- クラスのプロパティがコンテナの固定配列の場合、`obj.pool[port].push_back(pkt)` のように添字で選んだキューを更新できます（[#227](https://github.com/kurochan001/kirimasim/issues/227)）。
- クラスオブジェクトを使う設計でも、上書き処理とその呼び出し先がオブジェクトの状態に依存しなければ、通常の信号への `force`・`release`、変数への手続き的な `assign`・`deassign` を使えます（[#229](https://github.com/kurochan001/kirimasim/issues/229)）。
- `--result` と `--coverage` を併用すると、[結果ファイル](docs/spec/CLI.ja.md#28-結果ファイル2026-11-29-に承認)の `files.coverage_sha256` に、書き込みに成功したファイルの SHA-256 が `files.coverage` と同じ順で入ります。後の実行による上書きを検出できます。カバレッジと `first_error` の列番号は 1 始まりのバイト位置です。
- [VPI](docs/spec/VPI_SPEC.ja.md) は式の引数を値の取得時に呼び出し元で評価します。値を読まなければ式の副作用も発生しません。DPI-C では、呼び出し元が `disable` や `process::kill()` で終了したとき、中断したタスクの出力をコピーしないように修正しました。
- `--sim-threads` で上限を増やしても、小さな処理は native のスケジューラが直列に実行する場合があります。[CVA6 の測定結果](docs/measurements/2026-12-19/p7-exit/README.ja.md)

既定の VM は SIR を直接解釈します。`--tier=native` では対応する処理を生成 C++ で実行し、それ以外は VM で実行します。開発中のため、本番プロジェクトでの利用にはまだ適していません。

フロントエンドは slang の [`9ab65473`](cmake/Dependencies.cmake) に固定しています。上流の `93c005b9` に[修正 88 件](docs/notes/slang-patches.ja.md)を載せた版です。85 件は上流への報告を保留中です。4 番と 48 番は上流が変更を見送った後も独自に維持しています。仮想インターフェース型の式に対する通常のメンバー選択には上流の修正を使い、49 番は `get().cb.sig` のようにクロッキングブロックを経由する参照に絞りました。
構文を受理しても実行用の変換が未対応の場合があり、未対応の形は原則としてソース位置付きの診断で止まります。
[依存更新の記録](docs/notes/slang-93c005b9-update.ja.md)に修正、互換性の確認と残る差分を記載しています。

過去のリリースと各フェーズの完了時の記録は[変更履歴](CHANGELOG.ja.md)と[状況の履歴](docs/STATUS_HISTORY.ja.md)にあります。

<a id="p1-の機能別進捗"></a>

### 動くもの

[機能別の対応表](docs/P1_SUPPORT.ja.md)で型や実行条件ごとの制限を確認できます。
[実行例](docs/P1_FEATURES.ja.md)と[リファレンスマニュアル](docs/REFERENCE_MANUAL.ja.md)も参照してください。

- **RTL と値：** module、parameter、generate、interface/modport、package、任意幅の 2 値・4 値整数、
  real・string、固定配列・構造体、対応済みの動的配列・queue。
- **プロセス：** initial/always/final、comb/latch/ff、遅延、guard 付きの信号・式のイベント、
  [NBA](docs/GLOSSARY.ja.md#nba)・[event-NBA](docs/GLOSSARY.ja.md#event-nba)、automatic 捕捉、fork の join・名前付き fork の disable、call/ref、reactive 集合の program。
- **class：** [ソース対応範囲](docs/notes/class-source-execution.ja.md)内の段階的構築、型付き field、継承、
  直接・virtual method、待機する task、浅いコピー、cast。非 parameterized static プロパティは記憶域を共有します。
  [通常の信号・イベントの監視](docs/notes/class-independent-observers.ja.md)とも併用できます。
  [明示的なクロック処理の本体](docs/notes/class-clocked-execution.ja.md)でも、プロパティの読み書きや
  メソッドを実行できます。`always @(...)` でプロパティの変化も待てます。
  [task形式のclass cast](docs/notes/class-task-casts.ja.md)は失敗時に代入先を保持します。
  プロパティの bit、part、packed メンバーへのブロッキング書き込みも動きます。
- **ネット：** 強度、複数ドライバの解決、gate、広幅 UDP、alias、対応する静的端子の 6 種の有向 MOS・
  6 種の受動スイッチ、固定配列全体のポート。対応する静的な input/output の部分ポートは、物理的な強度と
  wired/pull/supply の実効的な net の種類を保ちます。整数の input/output で変換するときは、一方向に値を運ぶ
  [carrier](docs/GLOSSARY.ja.md#directed-carrier) を使います。対応する静的な部分 inout ポートは、carrier を作らず、
  [identity 接続](docs/GLOSSARY.ja.md#identity-edge)で同じ net のビットを共有します。
- **task と出力：** 対応済みの値の`%p`・`%0p`表示、即時・遅延 assertion、
  表示・実行時の書式と scan、file・memory I/O、乱数関数、
  plusargs、interface/program scope も含む VCD/FST、統計、資源上限。

### まだ動かないもの

- [クラスのインスタンスプロパティ](docs/P1_SUPPORT.ja.md#クラスのstaticプロパティと残るオブジェクトの境界)への `obj.done <= e` のようなノンブロッキング代入のうち、イベント、キュー、動的配列、連想配列を代入先にするもの。
- オブジェクトのプロパティを待つ `always_ff` と `iff`、プロパティを読む `always @*` と連続代入。
- クロッキングブロックのエッジのスキューと、動的配列やキューへの `$fread`。

その他の制限は[対応表の「残っている作業と対象範囲」](docs/P1_SUPPORT.ja.md#残っている作業と対象範囲)にあります。

### テスト結果

CTest・固定母集団・機能プローブは数える単位が異なるため、合計を比べる前に[件数のFAQ](docs/FAQ.ja.md#プローブctest固定母集団の件数が違うのはなぜですか)を確認してください。

<!-- counts:begin -->
<!-- tools/readme_counts.py が docs/counts.json から書く。手で直さない。 -->

記録した dev 全体は **32,596 件中 32,596 件成功**、スキップ 0 件、失敗 0 件です。内訳は単体 1,967、suite 29,694（生成器 564）、ツール 543、SIR 出力 35、Context 28、CLI・イベント回数 329 件です。P7 以降に行う人による照合 145 件のうち、完了は 0 件です（TEST_SUITE.md「人の抜き取り」）。
<!-- counts:end -->

開発版の[12 月 21 日の検証結果](docs/VALIDATION.ja.md#main-2026-12-21)と[今後の課題](docs/notes/composition-proposal.ja.md#今後の課題)を参照してください。外部テストは別に集計しています。

- [sv-tests](docs/VALIDATION_COUNTS.ja.md) は、Linux と macOS のどちらでも、344 件中 313 件に合格しました（2026-12-28）。
- このプロジェクトの IEEE 1800-2023 適合テスト [kirimasim-tests の夜間実行](https://github.com/kurochan001/kirimasim-tests/tree/90687317447feb368224b81b82c3db3d04853a34)（2027-01-01）では **22,951 件中 22,857 件（99.6%）** に合格しました。残りは未対応 67 件、不合格 26 件、既知の差 1 件です。試験群は `ecfba78`、kirimasim は `cca53658` で、0.7.6 との違いはバージョン番号だけです。
- [UVM 2020.3.2 の夜間実行](https://github.com/kurochan001/kirimasim-uvm-tests/blob/891c2f16d9dfebe103d3ee8f56681afae3fb5b9d/README.ja.md)（2026-12-31、kirimasim `60bc8211`、試験群 `cc07bf6`、DPI 無効）では **2,829 件中 2,376 件（84.0%）** が期待値と一致しました。内訳は実行結果の一致 2,277 件、期待どおりの拒否 99 件です。不一致 392 件の内訳はライブラリ実装 325 件、規格解釈 67 件です。未対応 61 件は、すべて DPI が必要なテストです。[最新の夜間結果](https://github.com/kurochan001/kirimasim-uvm-tests/blob/results/README.ja.md)で分類と実行条件を確認できます。

releaseは既定のイベント上限の検査が1件多くなります。`tools/local_ci.py` は、
dev・release・ASan・UBSan、静的規則、format、clang-tidy（LLVM 23）を `main` への push 前に手元の Mac で検査します。
GitHub では push とプルリクエストを Ubuntu 24.04 の 1 ジョブで検査し、
変更が `ci.yml` に列挙した文書に限られる場合を除き、Clang 23 で dev の全試験を実行します。
手動の全検査では macOS と対応する最古のコンパイラも確認します。
マシンごとの日付付きの実行は[検証件数の記録](docs/VALIDATION_COUNTS.ja.md)にあります。
suiteにスキップはありません。これらは日付付きの外部比較とは別の結果です。
元seedと混合後seedの区別、corpusの引継ぎと現在のバイナリによる再評価も検証ガイドに記載しています。
再現方法・限界は[検証ガイド](docs/VALIDATION.ja.md)、日時・条件付きの速度・メモリ測定は
[ベンチマーク](docs/BENCHMARKS.ja.md)にあります。
速度を上げた各段階とその効果は[kirimasim を速くするためにしたこと](docs/SPEEDUPS.ja.md)にまとめています。
コード・テスト・文書の行数は、日付つきのコミットについて[プロジェクトの規模](docs/PROJECT_SIZE.ja.md)に記録しています。

## ビルド

必要なものは CMake 3.28 以上、Ninja、Python 3.12 以上、libffi のビルドに使う `make`、C++23 compiler です。
GCC 13 以上、Clang 18 以上と libc++ 18 以上、Clang 19 以上と libstdc++ 13 以上、
または Apple clang 17 以上（Xcode 26）を使います。Clang 17/18 と libstdc++ の組では slang を C++23 として
ビルドできません。Linux・macOS に対応します。

最初の構成で固定版の slang、GoogleTest、standalone libfst、Z3、libffi 3.8.3（DPI-C 用）を取得します。
制約ソルバを外すには `-DKIRIMASIM_WITH_Z3=OFF`、libffi を外すには `-DKIRIMASIM_WITH_DPI=OFF` を指定します。
FST の依存準備には zlib/bzip2 の開発用 library も必要です（Debian/Ubuntu は `zlib1g-dev libbz2-dev`、
macOS は Command Line Tools SDK）。Meson、GTKWave、GLib、別の LZ4 は不要です。
設定と preset は[ユーザーマニュアル](docs/USER_MANUAL.ja.md#ビルドとバージョンの確認)にあります。

```sh
cmake --preset dev
cmake --build --preset dev
ctest --preset dev
```

各 preset の出力先は `build/<preset>/` です。他に `release`、`asan`、`ubsan`、`tsan`、`fuzz` があり、
[開発ガイド](docs/DEVELOPMENT.ja.md)に検査内容と push 前に必要な `tools/local_ci.py` を記載しています。

Linux x86-64（glibc 2.38 以降）と macOS 14 以降（arm64）向けのバイナリアーカイブを 0.6.2 から配布しています。中身は `bin/kirimasim`、
`include/svdpi.h`、カウンタの例、`LICENSE`、`THIRD_PARTY_NOTICES.md` です（D1）。VM はコンパイラなしで
アーカイブから動きます。`--tier=native` には `c++` という名前の C++20 コンパイラ（または `--cxx=` で
与えるもの）が要ります。`kirimasim lib-create` にはソースからのビルドが要ります。
GitHub Actions のワークフローは、`setup/` の setup action でアーカイブを入れられます
（[ユーザーマニュアル](docs/USER_MANUAL.ja.md#ci-でリリースを使う)）。0.7.2 以降のアーカイブには、
[kirimasim-unr](https://github.com/kurochan001/kirimasim-unr) の対応表を作る `bin/unr-targets` も入ります。

## 使い方

```sh
build/dev/src/driver/kirimasim [options] <file>... [+plusarg]...
build/dev/src/driver/kirimasim --load-sir=<file> [simulation options] [+plusarg]...
build/dev/src/driver/kirimasim parse [options] <file>...
build/dev/src/driver/kirimasim inspect [input options] <file>... [--instance=<path>] [--depth=<n>|all] [--format=text|json]
build/dev/src/driver/kirimasim lib-create [options] --top=<name> --out-dir=<dir> <file>...
build/dev/src/driver/kirimasim --help
build/dev/src/driver/kirimasim --version
```

`inspect` はシミュレーションを開始せず、既定では最上位のインスタンスを表示します。全階層のポートとパラメータを JSON で読むには `--depth=all --format=json` を付けます。[照会の例](docs/notes/p8-m1-proposal.ja.md#実装)

[`lib-create`](docs/spec/CLI.ja.md) は 1 つのトップモジュールから DPI-C ライブラリと SV ラッパーを生成します。`--tier=vm` と `--tier=native` を選べます。ソースからビルドした kirimasim が必要です。

リポジトリのルートから、付属の counter テストベンチを実行します。

```sh
build/dev/src/driver/kirimasim --top=tb \
  -Idocs/examples/user_manual/include -DCOUNTER_WIDTH=8 \
  -y docs/examples/user_manual docs/examples/user_manual/tb.sv +cycles=6
```

設計の stdout は `width=8 cycles=6` で始まり、`t=70 ns q=6` で終わります。
`-I` は include、`-y` は module library を探し、`-D` はコンパイル時の macro を設定します。
`+cycles=6` は設計が実行時に読む引数です。値なしの `-DNAME` は `1` を意味します。
シミュレータ自身のメッセージは stderr へ出します。

**C++ の生成から実行までを1行で行う。** `--tier=native` を指定すると、対応する RTL から C++ を生成し、`c++` でコンパイルしてシミュレーションを実行します。生成対象外のプロセスは VM で実行します。

```sh
build/dev/src/driver/kirimasim --tier=native bench/comb_chain.sv
```

**生成先を指定する。** 保存先には既定のキャッシュを使えます。先ほどのカウンタの C++ とコンパイル済みモジュールを `build/native-cache` に保存したい場合は、次のように指定します。

```sh
build/dev/src/driver/kirimasim --tier=native --cache-dir=build/native-cache \
  --top=tb -DCOUNTER_WIDTH=8 -f docs/examples/user_manual/files.f +cycles=6
```

**生成された C++ を読む。** シミュレーション後、次のコマンドでソースファイルの場所を表示し、読みたい `model.cpp` をエディタで開きます。

```sh
find build/native-cache -name model.cpp -print
```

短時間で終わる単発のテストには既定の VM が手軽です。長時間のシミュレーションや同じ設計の反復実行には、手元の設計で native と VM の所要時間を比べてください。[VM と native の使い分け](docs/USER_MANUAL.ja.md#native-workflow)

同じカウンタを SIR 形式 1 で保存し、実行時に `+cycles` を指定できます。

```sh
build/dev/src/driver/kirimasim --dump-sir=1 --top=tb -DCOUNTER_WIDTH=8 -f docs/examples/user_manual/files.f > build/counter.sir
build/dev/src/driver/kirimasim --load-sir=build/counter.sir +cycles=6
```

引数なしの `--dump-sir` は、設計の中身を確認するための診断形式 0 を出力します。

主な制御には `--top`、`--timescale`、`--single-unit`、`--seed`、`--max-time`、`--max-wall-time`、`--max-procs`、
`--init-values`、`--cond-x`、`--report-pulses`、`--bounds-check`、`--wave=<file>.vcd`、
`--dump-sir`、`--stats=json` があります。正確な既定値・対応する形・終了コードは
[リファレンスマニュアル](docs/REFERENCE_MANUAL.ja.md)、失敗の切り分けは[デバッグガイド](docs/DEBUGGING.ja.md)を参照してください。

## 仕組み

[![ソースまたは保存済み SIR を VM・生成 C++ が共有カーネルで実行する流れ。](docs/diagrams/execution-tiers.ja.svg)](docs/ARCHITECTURE.ja.md#処理の流れ)

kernel がスケジューリングと値演算を持ち、全実行層で共有します。`valsem` は独立した値の参照意味を提供します。
機構の行列、コンパイルした誤実装、参照比較、fuzz、sanitizer、静的検査で実装を検証します。
[構成](docs/ARCHITECTURE.ja.md)と[検証](docs/VALIDATION.ja.md)を参照してください。

## シミュレーション速度

**Ibex / CoreMark でのシミュレータ比較（2027-01-02）**

Ibex 上で CoreMark を 1 反復したときの kirimasim 0.7.6 native の実行時間は、4 値で **1.5618 秒**、2 値で **1.4313 秒** でした。Apple M5 Max で 0.7.6 と 0.7.5 の配布バイナリを同じラウンドで測定しました。

[![Ibex / CoreMark の実行時間 · 2027-01-02 · 1 反復・433,198 サイクル。各条件 7 回の中央値。短いほど高速です。 4 値 kirimasim 0.7.6 native 1.5618 秒、kirimasim 0.7.5 native 1.5471 秒、kirimasim 0.7.4 native † 1.6240 秒、kirimasim 0.7.3 native † 5.1791 秒、Xezim 0.11.8 standard † 5.2387 秒、Xezim 0.11.8 JIT † 4.6405 秒、Xezim 0.11.8 AOT † 4.6741 秒、Xezim 0.11.8 PGO + AOT † 4.1635 秒。 2 値 kirimasim 0.7.6 native 1.4313 秒、kirimasim 0.7.5 native 1.4646 秒、kirimasim 0.7.4 native † 1.4594 秒、kirimasim 0.7.3 native † 5.0465 秒、Verilator 5.054 † 0.1075 秒。 † 2026 年 12 月 29～30 日の測定値](docs/diagrams/ibex-coremark-0.7.6.ja.svg)](docs/BENCHMARKS.ja.md#ibex-0-7-6)

棒は各条件 7 回の中央値です。起動から終了までを測り、ビルド時間は除きました。kirimasim の 0.7.6 と 0.7.5 は手元の試験後に測り直しました。† は負荷に上限を設けた前回の測定値です。

**CVA6 / CoreMark でのシミュレータ比較（2027-01-01 – 2027-01-02）**

CVA6 上で CoreMark を 1 反復したときの kirimasim 0.7.6 native の実行時間は、4 値で **43.512 秒**、2 値で **43.438 秒** でした。4 値の図に Xezim 0.12.0 の標準、JIT、AOT、PGO + AOT を載せました。上下で横軸の目盛りが異なります。

[![CVA6 / CoreMark の実行時間 · 2027-01-01 – 2027-01-02 · 1 反復・1,051,805 サイクル。各条件 5 回の中央値。短いほど高速です。上下で横軸の目盛りが異なります。 4 値 kirimasim 0.7.6 native 43.512 秒、kirimasim 0.7.5 native 43.163 秒、kirimasim 0.7.4 native † 44.994 秒、Xezim 0.12.0 standard 2170.71 秒、Xezim 0.12.0 JIT 1679.67 秒、Xezim 0.12.0 AOT 1768.79 秒、Xezim 0.12.0 PGO + AOT 1593.88 秒。 2 値 kirimasim 0.7.6 native 43.438 秒、kirimasim 0.7.5 native 43.253 秒、kirimasim 0.7.4 native † 44.713 秒、Verilator 5.054 † 0.8631 秒。 † 2026 年 12 月 29～30 日の測定値](docs/diagrams/cva6-coremark-0.7.6.ja.svg)](docs/BENCHMARKS.ja.md#cva6-0-7-6)

棒は各条件 5 回の中央値です。起動から終了までを測り、ビルド時間は除きました。kirimasim の 0.7.6 と 0.7.5 は手元の試験後に測り直しました。† は負荷に上限を設けた前回の測定値です。

**Ibex と CVA6 での CoreMark 実行時間（2026-12-26）**

CVA6 は、Linux が動く、より大きなプロセッサです。表は同じ PC での完走時間の中央値で、Ibex は各条件 7 回、CVA6 は 5 回測りました。Verilator は 1 スレッドで実行しました。

| 回路 | モード | kirimasim 0.7.4 native | kirimasim 0.7.3 native | 比較対象 | 比較対象の実行時間 |
| --- | --- | ---: | ---: | --- | ---: |
| Ibex | 4 値 | 1.541 秒 | 5.001 秒 | Icarus Verilog 14.0 devel | 48.976 秒 |
| Ibex | 2 値 | 1.419 秒 | 4.932 秒 | Verilator 5.054 | 0.104 秒 |
| CVA6 | 2 値 | 42.253 秒 | 198.460 秒 | Verilator 5.054 | 0.860 秒 |

[測り方と範囲](docs/BENCHMARKS.ja.md#cva6-0-7-4) · [CVA6 での複数スレッドの結果（2026-12-19）](docs/measurements/2026-12-19/p7-exit/README.ja.md)

<details>
<summary>固定 25 回路での比較とその他の測定</summary>

**固定 25 回路（4 値、2026-12-26）**　規定回数と 1 回の実行時間を各 5 回測り、中央値の差を回路ごとに比較しました。表は kirimasim 0.7.4 native の速度比で、各行の比較対象を 1 倍とした幾何平均です。Xezim の出力が一致しなかった `gate_udp` は除きました。

| 比較対象（4 値） | 回路数 | kirimasim native が高速な回路数 | native の速度比 |
| --- | ---: | ---: | ---: |
| Xezim 0.11.8 | 24 | 22 | 12.01× |
| Xezim 0.11.8（PGO＋AOT） | 24 | 22 | 9.23× |

[回路ごとの比較図と秒数](docs/BENCHMARKS.ja.md#daily-0-7-4) · [0.7.3 での結果](docs/BENCHMARKS.ja.md#daily-2026-12-26) · [VM、Icarus、Verilator との比較（2026-12-12）](docs/BENCHMARKS.ja.md#p7-daily-2026-12-12) · [過去の 25 回路の測定](docs/BENCHMARKS.ja.md#v030-native-vm) · [Linux での Lyra を含む比較](docs/BENCHMARKS.ja.md#ibex-coremark-linux-lyra-single-unit)

[UVM の SPI 回帰試験](docs/BENCHMARKS.ja.md#p7-g6) · [CVA6 の並列実行](docs/BENCHMARKS.ja.md#p7-exit) · [CoreMark の最適化前後](docs/BENCHMARKS.ja.md#p15-coremark-2026-12-13)

</details>

## 貢献

現在受け付けるのは**仕様提案と Issue**です。質問・初期の案は
[Discussions](https://github.com/kurochan001/kirimasim/discussions)へお願いします。PR は無効です。
[貢献方法](CONTRIBUTING.ja.md)、[行動規範](CODE_OF_CONDUCT.ja.md)、[セキュリティ](SECURITY.ja.md)を参照してください。
商用シミュレータの結果は使用・受け入れをしません。[比較方針](docs/FAQ.ja.md#商用シミュレータでも確認していますか)を参照してください。

## ドキュメント

[オープンソースツールと認められた用途](docs/OPEN_SOURCE_TOOLS.ja.md)

公開する説明文書は、CHANGELOG、日付付き監査、公開済みの投稿草稿も含め、英語・日本語の全文を用意します。
食い違う場合は英語を正本とします。コード、生の診断、機械可読の証跡、正式なライセンスは元の識別子・文面を保ち、
日英のガイドから説明します。未追跡の非公開の引き継ぎ・草稿は公開文書の対象外です。

[文書ガイド](docs/README.ja.md)、[用語集](docs/GLOSSARY.ja.md)、[FAQ](docs/FAQ.ja.md)から利用できます。
[対応表](docs/P1_SUPPORT.ja.md)は現在の動作、[仕様](docs/spec/)は承認した契約、
[CHANGELOG](CHANGELOG.ja.md)と[状態の履歴](docs/STATUS_HISTORY.ja.md)は変更と過去の到達点を示します。
[整理前の README](docs/history/README_2026-11-01.ja.md)に、移動した経緯・比較表・性能の証跡を保存しています。

## ライセンス

Apache License 2.0 with LLVM Exceptions（`Apache-2.0 WITH LLVM-exception`）です。
[正式な LICENSE](LICENSE)、[日本語参照訳](LICENSE.ja.md)、[第三者ライブラリの表示](THIRD_PARTY_NOTICES.ja.md)を参照してください。
別の表示がないファイルはこのライセンスです。「The kirimasim Authors」はコミット履歴に記録した貢献者を指します。
