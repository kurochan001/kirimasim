# kirimasim

[English](README.md)

[ユーザーマニュアル](docs/USER_MANUAL.ja.md) · [リファレンスマニュアル](docs/REFERENCE_MANUAL.ja.md) · [文書ガイド](docs/README.ja.md) · [用語集](docs/GLOSSARY.ja.md) · [FAQ](docs/FAQ.ja.md)

[![CI](https://github.com/kurochan001/kirimasim/actions/workflows/ci.yml/badge.svg?branch=main)](https://github.com/kurochan001/kirimasim/actions/workflows/ci.yml?query=branch%3Amain)
[![Nightly](https://github.com/kurochan001/kirimasim/actions/workflows/nightly.yml/badge.svg?branch=main)](https://github.com/kurochan001/kirimasim/actions/workflows/nightly.yml?query=branch%3Amain)
[![C++23](https://img.shields.io/badge/C%2B%2B-23-00599C?logo=cplusplus&logoColor=white)](#ビルド)
[![Linux](https://img.shields.io/badge/OS-Linux-FCC624?logo=linux&logoColor=black)](#ビルド)
[![macOS](https://img.shields.io/badge/OS-macOS-000000?logo=apple&logoColor=white)](#ビルド)
[![License: Apache-2.0 WITH LLVM-exception](https://img.shields.io/badge/license-Apache--2.0%20WITH%20LLVM--exception-blue)](LICENSE)

kirimasim は、開発初期のオープンソース SystemVerilog シミュレータです。
既定の 4 値（0・1・X・Z）と IEEE 1800-2023 の時刻スロット全体のスケジューリングを保ち、
実用的な速さを目指します。実装に AI を使い、仕様・期待値・レビューは人が承認します。
[AI 方針](docs/spec/AI_POLICY.ja.md)を参照してください。

[最新リリース 0.7.0](https://github.com/kurochan001/kirimasim/releases/tag/v0.7.0) · [P7 完了](#現在の状態) · [関連リポジトリと kirima-meta](#関連リポジトリ)

**0.7.0（2026-12-19）で P7 が完了しました。** native のスケジューラは処理のまとまりごとに使うワーカー数を調整します。`--result` はカバレッジファイルの SHA-256 を記録します。 [バイナリと導入手順](docs/USER_MANUAL.ja.md#ビルドとバージョンの確認)

[P7 完了記録](docs/notes/p7-exit.ja.md) · [変更履歴](CHANGELOG.ja.md) · [テスト結果](#テスト結果) · [シミュレーション速度](#シミュレーション速度)

[![P0〜P7 は完了しました。0.7.0 は native の並列度調整とカバレッジのハッシュに対応し、SPI の全 10 条件で時間基準を満たしました。他のシミュレータとの UVM 速度比較は保留中です。P8 M1 と P12 M1〜M3 を利用できます。](docs/diagrams/development-progress.ja.svg)](#現在の状態)

<details>
<summary>P2〜P6 の完了時の記録（0.6.1 まで）</summary>

**2026-11-22 に P2 が完了しました（`main` の `c8eb34ee`）。**
検証済みの設計を中間表現 SIR の形式 1 で保存し、SystemVerilog ソースを読み直さずにシミュレーションできます。
固定 1,466 設計すべてで、ソースからの実行と保存した SIR からの実行が同じ期待結果を満たしました。
P2 完了時のローカル CI は 23 項目すべて成功しました。
[保存と実行の例](#使い方) · [P2 完了時の検証](docs/notes/p2-runtime-review.ja.md#p2-完了時の検証)

**0.3.0 で P3 が完了しました。** Ibex/CoreMark の native 実行は、4 状態で Icarus の **5.73 倍**、2 状態で単一スレッド Verilator の **1.018%** に達しました。通常実行は静的アイランドを有効にした 4 状態 VM です。`--tier=native` で対応する RTL を C++ にコンパイルでき、`--disable-pass=islands` で静的アイランドを無効にできます。[P3 完了時の実測](docs/BENCHMARKS.ja.md#p3-performance-targets)

**0.4.0 で P4 が完了しました（2026-12-01 に `d7700a67` で判定）。** native 実行では、生成した C++ と VM が遅延やイベント待ちをまたいで互いを呼び出し、待機する本体の入口点はそれぞれ対応できる層で動きます。条件を満たす静的アイランドは、融合した 1 回の生成コードの呼び出しで評価し、観測者、force、VPI があるときは通常の経路で評価します。Ibex/CoreMark の native 実行は、4 状態で P4 開始時のビルドの **0.978 倍**の時間（上限 1.05 倍以内）、2 状態で単一スレッド Verilator の **1.083%** の速さでした。2 状態の目標 1.40% には届かず、現在は P15 で追跡しています。[P4 完了時の記録](docs/notes/p4-exit.ja.md)

**0.5.0 で P5 が完了しました（2026-12-05 に `7ce341c4` で判定）。** kirimasim でテストベンチが動きます。Accellera UVM 2020.3.1 のライブラリ（kirimasim-uvm-tests の短いセット 31 件が、macOS と Linux arm64 の両方の層で、シード 1 と 73 で一致）、待機するインポートタスクを含む DPI-C のインポートとエクスポート、Z3 で解く制約付きランダム化、1 つのクロックの並行アサーション、クロッキングブロックと仮想インタフェース、併合できるカバレッジファイルを持つ機能カバレッジ、cocotb 2.1.0 が使う VPI です。[P5 終了の記録](docs/notes/p5-exit.ja.md)・[P5 計画](docs/notes/p5-plan.ja.md)

**0.6.0 で P6 が完了しました（タイミング計画の最後のマイルストーン M8 の後、2026-12-06 に判定）。** kirimasim で、`trireg` ネットと `alias`、パルスの制御を含むあらゆる形のモジュールパス、負の制限を含む 12 種のタイミングチェック、モジュールパスとタイミングチェックの VPI、`$sdf_annotate` が動きます。IHP sg13g2 のセル 358 個のネットリストは、OpenSTA の SDF ファイルとタイミングチェックつきで、両方式で 20,000 サイクル RTL と一致し、Icarus 13.0 と同じチェックサムを出します。P6 の並列実行の部分は P7 に移しました。埋め込みの計画もともに移しましたが、2026-12-07 に P6 に戻しました。[受け入れの記録](docs/notes/p6-acceptance-execution.ja.md)・[P6 タイミング計画](docs/notes/p6-timing-plan.ja.md)

**P6 の埋め込みの計画が、0.6.1 で完了しました（5 つのマイルストーンが 2026-12-07 までに終了条件を満たしました）。** `kirimasim lib-create` は、設計から DPI-C のライブラリを作ります。ヘッダー、共有ライブラリと静的ライブラリ、そして SystemVerilog のホストが設計のトップの代わりにコンパイルするラッパーのモジュールです。kirimasim と Verilator 5.054 がホストとしてライブラリを動かし、各インスタンスは波形をそれぞれ自分のファイルに書きます。Ibex の CoreMark では、Verilator の中のライブラリは、同じ実行層の kirimasim の直接の実行との差が 0.4 秒以内です。[埋め込みの計画](docs/notes/p6-embedding-plan.ja.md)・[Ibex を含む M4 の記録](docs/notes/p6-embedding-m4-execution.ja.md)

</details>

フロントエンドは [slang](https://github.com/MikePopoloski/slang) のパーサとエラボレータを使います。
固定したフォークの修正 56 件と上流への報告状況は[パッチ台帳](docs/notes/slang-patches.ja.md)にあります。

Xは不定、Zは高インピーダンスを表し、4値の`logic`と2値の`bit`の違いは[値の用語説明](docs/GLOSSARY.ja.md#four-state)で確認できます。

kirimasim は、きちんとした規格がある言語のシミュレータの開発が AI でどこまでできるかを試したい、
という個人的な興味から、2026 年 10 月に開発を始めました。
UVM の参照実装をそのまま動かすこと、実用的な速さ、言語の仕組みごとの体系的な検証を目指しています。
開発の動機と AI を使った開発の方針は[開発の背景（Qiita）](https://qiita.com/sukimaengineer/items/c7c3db97258b201fb169)にまとめています。

## 関連リポジトリ

[kirima-meta](https://github.com/kurochan001/kirima-meta/blob/main/README.ja.md) は、kirimasim を含む 11 リポジトリの版をまとめて管理します。
kirimasim 単体を使う場合は、このリポジトリの[ビルド手順](#ビルド)から始められます。

記録された版の組み合わせを再現するには、kirima-meta のルートで `python3 scripts/meta.py sync --locked` を実行します。
[基準構成 `2026.12.1`](https://github.com/kurochan001/kirima-meta/blob/b0da79695d9199122cf5a9d8840fe8ccd28cb1c6/manifest.lock.json) は結合検証前です。
実際に組み合わせてテストした版は[互換表](docs/COMPATIBILITY.ja.md)にまとめています。

![青緑の枠は kirima-meta が管理する 11 リポジトリです。kirimasim は slang のフォークで設計を解析し、テストと RTL 例を実行します。回帰実行と性能測定は kirimasim を呼び出し、UNR はその結果を読みます。kirimasim は VPI で kirimasim-ams を読み込み、kirimaspice と連携します。FMI 連携は計画中です。枠外に上流の slang、フォーマル検証の 3 リポジトリ、VS Code 拡張、UVM 検証環境のテンプレートを示します。](docs/diagrams/related-repositories.ja.svg)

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

**フォーマル検証、結果の閲覧、UVM 検証環境の構築**には、次の 5 リポジトリも使えます。これらは `kirima-meta` の管理対象外です。

| リポジトリ | 役割 |
| --- | --- |
| [kirimasim-formal](https://github.com/kurochan001/kirimasim-formal) | InFormal のフォークです。同期 RTL の `assert` と `cover` を指定した深さまで検査します。 |
| [kirimasim-formal-native](https://github.com/kurochan001/kirimasim-formal-native) | slang と Z3 を使う独自の有界モデル検査器です。 |
| [kirimasim-formal-tests](https://github.com/kurochan001/kirimasim-formal-tests) | 2 つの検査器を共通の期待値と照合し、反例を kirimasim で再生します。 |
| [kirimasim-vscode](https://github.com/kurochan001/kirimasim-vscode) | 開発中の V0 では保存済みのシミュレーション、フォーマル検証、UNR U0 の結果を閲覧できます。P14 の統合デバッグは提案段階です。 |
| [kirimasim-uvm-template](https://github.com/kurochan001/kirimasim-uvm-template) | kirimasim と周辺ツールを使い、SoC のブロック検証を検証計画からサインオフまで扱う UVM 検証環境のテンプレートです。開発中で、題材の小さな DMA エンジンの仕様書はできていますが、検証環境の本体はまだありません。 |

<a id="段階"></a>

## フェーズ

フェーズは開発目標の区分、実行の層（tier）は設計を動かす方式であり、P1が第1層、P3が第2層となる関係は[用語集](docs/GLOSSARY.ja.md#execution-tier)で確認できます。

| フェーズ | 目的 | 状態 |
| --- | --- | --- |
| P0 | ビルド・CI・仕様・テストの土台 | 完了 |
| P1 | front、共有 kernel、第 1 実行層。一覧の範囲を実行し、Icarus 13.0 と 188 プローブで比較 | 完了（2026-11-15 に `241e6aaf` で判定） |
| P2 | SIR v1 と runtime 境界の確定 | 2026-11-22 完了。[終了時の検証結果](docs/notes/p2-runtime-review.ja.md#p2-完了時の検証) |
| P3 | 第 2 層の C++ 生成と現実的な RTL 性能目標の達成 | 0.3.0 で完了。[完了時の実測](docs/BENCHMARKS.ja.md#p3-performance-targets) |
| P4 | 待機をまたぐ VM・生成 C++ 呼び出し、中間信号の観測、静的アイランドの融合評価と直接の読み書き | 0.4.0 で完了。[完了時の記録](docs/notes/p4-exit.ja.md)。Ibex の 2 値の速度目標は [P15](docs/notes/p15-fewer-events-plan.ja.md) 以降に持ち越します。P8 に向けた準備を提案中（[4a、4b](docs/notes/p8-preparation.ja.md#p4)） |
| P5 | UVM の最小実行から DPI-C、制約付きランダム化、並行 SVA、機能カバレッジ、残り VPI までを段階的に追加 | 0.5.0 で完了。[終了の記録](docs/notes/p5-exit.ja.md)に、後回しにした形も載せた。[TEST_SUITE](docs/spec/TEST_SUITE.ja.md) の 145 件は P7 以降に人が規格と照合する。P8 に向けた準備を提案中（cocotb を含む [5a〜5e](docs/notes/p8-preparation.ja.md#p5)） |
| P6 | スイッチレベルのモデル化、タイミング、埋め込み | [タイミングと SDF](docs/notes/p6-timing-plan.ja.md) は 0.6.0 で完了し、[ネットリストの受入試験](docs/notes/p6-acceptance-execution.ja.md)は両層で合格しました。[埋め込み](docs/notes/p6-embedding-plan.ja.md)は 0.6.1 で `lib-create` と[インスタンス別の波形出力](docs/notes/p6-embedding-m4-execution.ja.md)に対応しました。 |
| P7 | テストベンチの高速化、RTL 性能の確認、並列実行の評価 | 0.7.0 で完了。[UVM W1〜W5](docs/notes/p7-uvm-baseline.ja.md)、[並列実行 M0〜M5](docs/notes/p6-parallel-execution-plan.ja.md#実装)、[完了記録](docs/notes/p7-exit.ja.md)。外部との UVM 速度比較は保留。 |
| P8 | デザイン照会：デザインの階層構造や任意のインスタンスに関する情報を、シミュレーションせずに `kirimasim inspect` の JSON、保存したデザインデータベース、VPI 静的オブジェクト、Python ライブラリで読む | [計画](docs/notes/p8-design-introspection-plan.ja.md)を承認。M1 の [`kirimasim inspect`](docs/spec/INTROSPECTION_SPEC.ja.md) は実装済み。設計データベースの保存は M1b で提案予定 |
| P9 | Python からのシミュレーションの制御：一時停止と再開、指定した時刻までの実行、値の読み書き、force と release、ブレークポイント。ソケット上の制御プロトコルと、スクリプトにも Python の対話モードにも使える Python ライブラリで行い、インタプリタは組み込まない | 提案、未承認（[計画](docs/notes/p9-simulation-control-plan.ja.md)）。P8 のシミュレーション中のアクセスを引き継ぐ |
| P10 | 回帰テストのツールのための、機械が読める安定した出力：実行ごとの結果ファイル、まとめ方の規則付きのカバレッジの JSON、デザインの指紋。検証計画の並列実行と Excel の報告書は姉妹プロジェクト [kirimasim-regress](https://github.com/kurochan001/kirimasim-regress) で行う | M1 は main に実装済み。`--result=<file>` と `--fail-on-error` が使えます（[結果ファイルの仕様](docs/spec/CLI.ja.md)）。M2a で `kirimasim.coverage/1` にコードカバレッジの計測点を追加。M2b は P5.5 とともに入った。M3 は提案中（[計画](docs/notes/p10-regression-outputs-plan.ja.md)） |
| P11 | 回帰テストのトリアージのためのチェックポイント：シミュレーションの保存と復元、プロセス内の高速なスナップショット、force・plusarg・種を変えた 1 つの状態からの分岐、2 つの実行が最初に食い違う位置を見つけるスロットごとの状態のダイジェスト。トリアージの作業の流れは [kirimasim-regress](https://github.com/kurochan001/kirimasim-regress) で行う | 提案、未承認（[計画](docs/notes/p11-checkpoint-triage-plan.ja.md)）。P9 の止まれる位置の上に作る |
| P12 | デザインのコードカバレッジ：行と分岐、トグル、式、FSM の状態と遷移。インスタンスごとに数え、評価順の設定ごとに各実行層で回数をそろえ、機能カバレッジ（P5.5、P10 M2）と同じカバレッジのファイルに書く。目標、除外、まとめ、報告書は [kirimasim-regress](https://github.com/kurochan001/kirimasim-regress) で行う | 0.6.2 に [M1〜M3](docs/notes/p12-code-coverage-plan.ja.md) を収録しました。行と分岐の計数は[照合 98 件](docs/measurements/2026-12-13/p12-m2/summary.ja.md)すべてに合格し、トグルは安定したタイムスロット間のビット遷移を数えます。式と FSM のカバレッジ（M4、M5）は P7 の後に実装します。 |
| P13 | 波形ビューア Surfer との連携：Surfer が使う読み込みライブラリで VCD と FST を確かめ、その制御プロトコル（WCP）の Python クライアントで、選んだ時刻と信号で波形を開き、P9 で一時停止した実行にビューアを追従させ、CXXRTL デバッグサーバープロトコルへのブリッジでライブ表示する。kirimasim は Surfer のものを何もリンクせず、ビューアを必要としない。[kirimasim-regress](https://github.com/kurochan001/kirimasim-regress) はトリアージで失敗を Surfer で開く | 2026-11-30 に承認、未着手（[計画](docs/notes/p13-waveform-viewer-plan.ja.md)）。順序：M1 は P8 M1 の直後、M2 は P8 M3 の後、M3 は P9 M5 の後、M4 は M3 の後 |
| P14 | 回路図、トレース、VS Code での統合デバッグ表示：SIR から作り、elkjs で配置し、VS Code の拡張機能で描く回路図。ドライバとロード、ファンインとファンアウトのコーン。波形や一時停止した実行の値を回路図とソースに注釈する。エディタ、回路図、Surfer の間の WCP によるクロスプロービング | 提案、未承認（[計画](docs/notes/p14-integrated-debug-plan.ja.md)）。測定付きのプロトタイプ M0 は main 以外のものを必要としない。順序の位置は保守者が決める |
| P15 | イベント処理を減らした同期 RTL の実行：クロック付きメンバーを含む広い融合領域とメンバーをまたぐ NBA の区間、領域外のものが途中で動くことも観測することもないところでのクロック端ごとに 1 回のカーネルの入口、小さな生成本体、活動範囲のまとめての評価。どれも結果は参照アルゴリズムと等しく、イベント経路を戻り先とする。Ibex で Verilator との差を詰めることを目指す | [M0 の測定結果](docs/notes/p15-m0-measurements.ja.md)を公開済み。[M1 と M2](docs/notes/p15-fewer-events-plan.ja.md#implementation) は進行中です。循環する処理の中でも、生成できるものは C++、残りは VM で実行します。外部からの介入がないと確認できたクロック付きのコピーと後続の組合せコピー列を、1 回の生成コード呼び出しで実行できます。 M3 では条件を満たす分岐のない 2 値の処理に整数の一時変数を使います。ほかのシミュレータの公開文書から取り入れる [5 つの高速化の試作](docs/notes/p15-fewer-events-plan.ja.md#speed-trials)を 2026-12-19 に承認しました。まだ始めていません。 |
| P16 | 複数クロックのアサーションと言語の残り：どのクロッキングイベントでも動く並行プロパティと標本履歴（`$past` のゲート式を含む）、手続きの中のアサーション、`expect` と推論されるクロッキングの関数、どのスコープでも使える `let`、値として使うイベントと `wait_order`、チェッカー、複数クロックのシーケンスとプロパティとグローバルクロッキング、非同期の打ち切りと再帰プロパティ、残りの `randsequence` の形と `shuffle` | 2026-12-14 に承認、進行中（[計画](docs/notes/p16-assertions-language-plan.ja.md)、`84430350` での[調査](docs/notes/p16-survey.ja.md)）。kirimasim-tests の[未対応を減らす](docs/notes/unsupported-reduction-plan.ja.md)ため、[M2](docs/notes/p16-m2-proposal.ja.md) と [M7](docs/notes/p16-m7-proposal.ja.md) を先に実装した。M1 は P12 の M4・M5 の後。カーネル側のマイルストーンは P15 と交代で進める |
| P17 | 配列・構造体の全体と、配列のメソッド：`map`、どの `with` 句でも使える `item.index`、連想配列の検索メソッド、アンパック配列の連結、代入先としての代入パターン、アンパック構造体と動的配列のビットストリームキャスト、配列の全体の比較 | 2026-12-19 に承認（[計画](docs/notes/unsupported-reduction-plan.ja.md)）。配列のメソッドの M1（[結果](docs/notes/p17-m1-proposal.ja.md#結果2026-12-20)）、アンパック配列の連結の M2（[結果](docs/notes/p17-m2-proposal.ja.md#結果2026-12-20)）、代入先としての代入パターンの M3（[結果](docs/notes/p17-m3-proposal.ja.md#結果2026-12-20)）、ビットストリームキャストの M4（[結果](docs/notes/p17-m4-proposal.ja.md#結果2026-12-20)）、どこにある配列・構造体の全体も扱う M5（[結果](docs/notes/p17-m5-proposal.ja.md#結果2026-12-20)）がすべて完了。P16 の M2・M7 の後、P16 の残りの前に進める。kirimasim-tests の 1,083 本が、最初にこれらの形で止まる |

仮想インターフェースの対応範囲は [SIR_SPEC](docs/spec/SIR_SPEC.ja.md) に記載しています。
P5 が後回しにした形は、[P5 の終了記録](docs/notes/p5-exit.ja.md#後回しにしたもの)にあります。
VS Code での統合デバッグ表示（P14）は提案中です。デザインのコードカバレッジ（P12）、波形ビューア Surfer との連携（P13）、同期 RTL のイベント処理の削減（P15）は計画が承認済みです。
VHDL とアナログ・混合信号の実行は現在の言語対象外です。

DPI-C 関数の import は、両方の実行方式でスカラー、packed 引数、固定長配列を渡せます。macOS と Linux で、open array の 20 の設計（次元 1〜4 × 要素の種類 5 つ）を、両方の実行方式で、ソースからと保存した SIR からそれぞれ動かして確かめました。新しい検証には UVM 2020.3.2 を使います。`--uvm-dpi` でコマンドライン取得、正規表現、HDL 信号の読み書きと force・release を有効にできます。[リファレンスマニュアル](docs/REFERENCE_MANUAL.ja.md#dpi-scalar-imports)

中断を伴わない DPI-C タスクは、packed データと open array を渡し、出力を SV に書き戻せます。cocotb 2.1.0 ではクロック、リセット、メモリ、パラメータ、force・release を検証しました。macOS と Linux でそれぞれ60回実行し、Icarus 13.0 と同じ値・時刻を観測しました。[検証記録](docs/notes/p5-uvm-bringup.ja.md#foreign-integration)

DPI-C の関数 export により、C から現在の SV スコープにある関数を呼び、スカラーや packed 引数の結果を受け取れます。制約付きランダム化では、有効な制約ブロックの `solve before` を適用し、循環順序を診断します。 [検証記録](docs/notes/p5-uvm-bringup.ja.md#exports-and-ordering)

C の `context` インポートタスクから、エクスポートした SV タスクを呼び出せます。macOS arm64 と Linux x86-64・arm64 では、SV 側で遅延、イベント制御、`wait` による待機が可能です。SV タスクが戻ると C 側の処理が再開します。[DPI-C の対応範囲](docs/REFERENCE_MANUAL.ja.md#dpi-scalar-imports)

機能カバレッジでは `wildcard bins`、`ignore_bins`、`illegal_bins` に対応し、除外後に空になったビンを達成率の分母から外します。 [検証記録](docs/notes/p5-uvm-bringup.ja.md#coverage-and-export-tasks)

## 現在の状態

<a id="状況2026-11-01"></a>

**0.7.0 で P7 が完了しました。** 2026-12-14 に保守者が [UVM 高速化の 5 項目](docs/notes/p7-uvm-baseline.ja.md)を完了と判定しました。W1 で段階別の計測ツールを追加し、W2 で VM がヒープを回収するタイミングを変更しました。W3 で 1 回の VM 実行内でのみ使う解析表の設計ダイジェストの計算を省き、W4 でサブルーチンの書き込み範囲の解析を高速化しました。W5 で保存 SIR のテキストとリストの記憶域の上限をそれぞれ 256 MiB に引き上げ、`spi_avip` の全 5 試験を[保存した SIR から実行](#シミュレーション速度)できるようになりました。標準出力はソースからの実行と一致しました。

[完了時の測定](docs/measurements/2026-12-19/p7-exit/README.ja.md)では UVM 2020.3.2 で SPI の全 10 条件が時間基準を満たしました。[名前表の試験](tests/context/run_name_table.py)では、固定 25 回路と Ibex の全 1,872 宣言が両モードで見つかりました。測定開始時に `bug` ラベルの未解決 Issue は [#286](https://github.com/kurochan001/kirimasim/issues/286) と [#287](https://github.com/kurochan001/kirimasim/issues/287) の 2 件で、修正はこのリリースの後に入れます。

[他のシミュレータとの UVM 速度比較](docs/measurements/2026-12-19/p7-exit/README.ja.md#外部との速度比較は保留)は保留中です。Verilator 5.054 は SPI のシーケンス参照 2 か所を受け付けませんでした。Xezim 0.11.7 dev ではスコアボードの結果は一致しましたが、4 種類の転送幅すべてでデータが異なりました。

**0.7.0 の変更**（[変更履歴](CHANGELOG.ja.md)）

- クラスのプロパティがコンテナの固定配列の場合、`obj.pool[port].push_back(pkt)` のように添字で選んだキューを更新できます（[#227](https://github.com/kurochan001/kirimasim/issues/227)）。
- クラスオブジェクトを使う設計でも、上書き処理とその呼び出し先がオブジェクトの状態に依存しなければ、通常の信号への `force`・`release`、変数への手続き的な `assign`・`deassign` を使えます（[#229](https://github.com/kurochan001/kirimasim/issues/229)）。
- `--result` と `--coverage` を併用すると、[結果ファイル](docs/spec/CLI.ja.md#28-結果ファイル2026-11-29-に承認)の `files.coverage_sha256` に、書き込みに成功したファイルの SHA-256 が `files.coverage` と同じ順で入ります。後の実行による上書きを検出できます。カバレッジと `first_error` の列番号は 1 始まりのバイト位置です。
- [VPI](docs/spec/VPI_SPEC.ja.md) は式の引数を値の取得時に呼び出し元で評価します。値を読まなければ式の副作用も発生しません。DPI-C では、呼び出し元が `disable` や `process::kill()` で終了したとき、中断したタスクの出力をコピーしないように修正しました。
- `--sim-threads` で上限を増やしても、小さな処理は native のスケジューラが直列に実行する場合があります。[CVA6 の測定結果](docs/measurements/2026-12-19/p7-exit/README.ja.md)

既定の VM は SIR を直接解釈します。`--tier=native` では対応する処理を生成 C++ で実行し、それ以外は VM で実行します。開発中のため、本番プロジェクトでの利用にはまだ適していません。

フロントエンドは slang の [`79e5421f`](cmake/Dependencies.cmake) に固定しています。上流の `93c005b9` に[修正 56 件](docs/notes/slang-patches.ja.md)を載せた版です。53 件は上流への報告を保留中です。4 番と 48 番は上流が変更を見送った後も独自に維持しています。仮想インターフェース型の式に対する通常のメンバー選択には上流の修正を使い、49 番は `get().cb.sig` のようにクロッキングブロックを経由する参照に絞りました。
構文を受理しても実行用の変換が未対応の場合があり、未対応の形は原則としてソース位置付きの診断で止まります。
[依存更新の記録](docs/notes/slang-93c005b9-update.ja.md)に修正、互換性の確認と残る差分を記載しています。

過去のリリースと各フェーズの完了時の記録は[変更履歴](CHANGELOG.ja.md)と[状況の履歴](docs/STATUS_HISTORY.ja.md)にあります。

### 動くもの

正確な型・寿命・選択・実行文脈の制限は [P1 対応表](docs/P1_SUPPORT.ja.md)、
実行できる例は [P1 の機能例](docs/P1_FEATURES.ja.md)にあります。

- **RTL と値：** module、parameter、generate、interface/modport、package、任意幅の 2 値・4 値整数、
  real・string、固定配列・構造体、対応済みの動的配列・queue。
- **プロセス：** initial/always/final、comb/latch/ff、遅延、guard 付きの信号・式のイベント、
  [NBA](docs/GLOSSARY.ja.md#nba)・[event-NBA](docs/GLOSSARY.ja.md#event-nba)、automatic 捕捉、fork の join・名前付き fork の disable、call/ref、reactive 集合の program。
- **class：** [ソース対応範囲](docs/notes/class-source-execution.ja.md)内の段階的構築、型付き field、継承、
  直接・virtual method、待機する task、浅いコピー、cast。非 parameterized static プロパティは記憶域を共有します。
  [通常の信号・イベントの監視](docs/notes/class-independent-observers.ja.md)とも併用できます。
  [明示的なクロック処理の本体](docs/notes/class-clocked-execution.ja.md)でも、プロパティの読み書きや
  メソッドを実行できます。トリガー評価はobjectに依存しない範囲です。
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

### P1 の機能別進捗

P1 で扱った機能について、後続フェーズで追加した対応と残る制限をまとめています。
**一部対応は、すべての形・組合せの実装完了を意味しません。** 検証した正確な境界はリンク先の対応表にあります。
slang が構文を受理するだけでは、実行への対応に数えません。

| 分野 | 実装・検証済みの範囲 | 残る作業 |
| --- | --- | --- |
| フロントエンドと RTL の値 | 固定した slang（[台帳](docs/notes/slang-patches.ja.md)）、[フロントエンドの上限](docs/notes/elaboration-limits-execution.ja.md)・[互換モード](docs/notes/compatibility-execution.ja.md)、module・階層・package・generate、整数・real・string、固定配列・構造体 | 未対応の変換形、ユーザー定義ネット型など、[P1 対応表](docs/P1_SUPPORT.ja.md)の境界 |
| スケジューリングとプロセス | 全時刻スロット領域、対応範囲内の手続き・automatic 捕捉・信号／式イベント・NBA/event-NBA・program・名前付き fork の disable | 残る [managed event](docs/GLOSSARY.ja.md#managed-event)／制御の形、object 依存の監視、より広い clocking |
| 動的コンテナ | 共有 heap、型付き SIR/VM、回収、動的配列・queue、対応済みの実行時配列メソッド、整数・文字列・クラスハンドル・[構造体をキーとする連想配列](docs/spec/SIR_SPEC.ja.md#p2-の構造体をキーとする連想配列)、[実引数だけに反応するワイルドカード関数呼出し](docs/notes/wildcard-function-dependencies.ja.md)、[静的な整数コンテナの暗黙監視](docs/notes/implicit-container-execution.ja.md) | キューのスライスへの代入、[コンテナ対応表](docs/P1_SUPPORT.ja.md#動的コンテナの共通基盤)にある感度・要素型・格納の制限 |
| class | 構築、型付き field、継承、直接／virtual call、待機する task、cast、[明示クロック本体の object 操作](docs/notes/class-clocked-execution.ja.md)、[comb/latch のclass操作](docs/notes/class-implicit-execution.ja.md)、プロパティの選択部分へのブロッキング代入、特殊化ごとの static プロパティ、単一の event フィールド、対応する関数の `ref` 引数 | プロパティへの NBA、event 配列、オブジェクトに依存する静的な監視などの[class の境界](docs/P1_SUPPORT.ja.md#クラスのstaticプロパティと残るオブジェクトの境界) |
| ポートと force/release | 固定配列・対応する静的部分 input/output/inout、実効 net kind、方向付き整数変換、登録 net の force/release | より広い部分接続・保持したポート identity、変換と force の組合せ、未対応の代入先 |
| net・gate・UDP・switch | 強度の解決、広幅UDP、対応する静的端子での6種の有向MOS・6種の受動switch | より広いswitchとportの組み合わせ |
| 書式と入出力 | ソースの `%p`・`%0p`、[クラスハンドルの識別表示](docs/spec/SYSTEM_TASKS.ja.md#39-p-と-0p)、捕捉した強度の `%v`、対応済みの scan・file/memory I/O・多次元整数 `$fread` | [P1 対応表](docs/P1_SUPPORT.ja.md#書式と入力の制限)にある残る格納形式の表示と、入力・選択の組合せ |
| specify と timing | [スカラーパス](docs/notes/specify-execution.ja.md)、[条件付きパス](docs/notes/specify-state-execution.ja.md)、ベクトル端子、エッジ依存パス、パルス制御、タイミングチェック、[SDF の反映](docs/notes/p6-sdf-execution.ja.md) | 受動接続のパスと [P6 の対象外の SDF 形式](docs/notes/p6-sdf-execution.ja.md) |
| VPI | [ライブラリの明示的な読み込み、登録した呼び出しとコールバック](docs/notes/vpi-execution.ja.md)、静的な数値の取得、変数への書き込みと force/release、[ネット全体の force/release](docs/notes/vpi-net-write-execution.ja.md)、[対象のネット全体とビットへの即時・遅延付き deposit](docs/spec/VPI_SPEC.ja.md#値遅延モード予定されたイベントp56-スライス-2)、[符号なしの packed ビットの参照](docs/notes/vpi-packed-bit-values.ja.md)、[次時刻の観測](docs/notes/vpi-next-time-callback.ja.md) | ネットのビット単位の force/release、範囲選択への書き込み、受動接続への deposit、その他のオブジェクト・API・コールバック。[P5 の cocotb 2.1.0 の結果](docs/notes/p5-exit.ja.md)を参照 |
| 波形 | interface/program scope、alias、filter、glitch 出力、dump 制御を含む VCD と [native FST](docs/notes/fst-execution.ja.md) | 拡張の強度 dump、class/動的データ。FST の viewer 互換性・性能は未確認 |

P1 完了時の範囲は [P1_SCOPE](docs/spec/P1_SCOPE.ja.md) で定めています。現在の対応範囲は [P1 対応表](docs/P1_SUPPORT.ja.md)と[リファレンスマニュアル](docs/REFERENCE_MANUAL.ja.md)にあります。

### まだ動かないもの

#### P1 完了時の範囲とその後の課題

P1 では、**Icarus Verilog 13.0 との比較に固定の 188 プローブを使いました**。
その一覧を超えて Icarus との同等性は主張しません。テスト件数の割合で判定するものでもありません。

P1完了時（`241e6aaf`）には、固定188プローブのうち186件を評価しました。対象外は `wire real` 拡張と、`dense_udp_coverage` のフロントエンドでの時間切れでした。[Linuxの測定](docs/measurements/2026-11-14-wsl2/icarus13-closed-exit-linux-241e6aaf.json)・[macOSの測定](docs/measurements/2026-11-14/icarus13-closed-exit-macos-241e6aaf.json)

11月19日のdevビルドでは、固定版slang `e81bcd25` で `dense_udp_coverage` が通りました。Icarus 13.0との比較では **188件中187件を評価**し、対象外は `real_net` のみ、必須範囲の不足と独立した失敗はともに0件でした。Icarusの出力が期待値と異なる25件は前回と同じです。[固定版の比較](docs/measurements/2026-11-19/slang-e81bcd25-probes.json)・[25件の判断根拠](docs/notes/p1-reference-mismatch-grounds.ja.md)

別の [VPI と queue の追跡調査](docs/notes/vpi-packed-bit-values.ja.md)では、packed のビットを符号なしで扱う修正をしました。
この一覧の外にある、queue の暗黙の感度で実行できない 2 件も記録しています。

[VPI の最初の実行範囲](docs/notes/vpi-execution.ja.md)は、第 1 層で動きます。`--vpi=<file>` による明示的な読み込み、
task と関数の登録、静的な数値の reflection、変数の書き込みと force/release、対応する callback が使えます。
[release の結果](docs/notes/vpi-release-results.ja.md)は、指定された形式で返します。
[値の形式の自動選択](docs/notes/vpi-object-value-formats.ja.md)では、読み取り、callback、release のいずれでも、
宣言された scalar、integer、real、packed vector を区別します。
[automatic の整数引数全体](docs/notes/vpi-argument-declarations.ja.md)は、宣言の範囲と scalar/vector の情報を保ったまま、
ビットを読み取れます。即時の書き込みは、書き込み権限のある引数に限ります。保存した view は元の呼び出しに結び付いており、その呼び出しの終了後のアクセスは拒否します。
[VPI の deposit](docs/spec/VPI_SPEC.ja.md#値遅延モード予定されたイベントp56-スライス-2) では、書き込み可能なネットを即時または遅延付きで更新できます。
1 ビットを更新するには `vpi_handle_by_index` で `vpiNetBit` を取得します。システムタスクの引数に渡したネットの選択は読み取り専用です。
[ネット全体の force/release](docs/notes/vpi-net-write-execution.ja.md) は HDL と所有権を共有し、コールバックからの再入にも対応します。cocotb 2.1.0 が使う VPI は P5 で動きます。

[specify の最初のスカラー範囲](docs/notes/specify-execution.ja.md)は、module path を実行します。12 種の遷移の遅延、入力時刻での選択、
既定の慣性除去、force 中の継続を含みます。
[単純な状態依存の `if`／`ifnone`](docs/notes/specify-state-execution.ja.md)も、機能上の到着時点の条件で選びます。
vector と条件付きのエッジ依存の path、pulse control、timing check、`$sdf_annotate` は P6 で動きます。受動接続の path は残作業です。

残る課題は、文書化した範囲を超える VPI、上記の残る specify の形、`%p` の一部の格納形式、
オブジェクトに依存する静的な監視、プロパティへの NBA、残る暗黙の感度とコンテナ・イベントの組み合わせ、
[P1 対応表](docs/P1_SUPPORT.ja.md)にある port/force、入力、選択の組み合わせです。
対応する静的な部分 inout ポートは、[物理的な identity](docs/notes/partial-inout-port-execution.ja.md)を使います。
[ソースのパターン表示](docs/notes/source-pattern-formatting.ja.md)は、[共有の renderer](docs/GLOSSARY.ja.md#shared-renderer)と SIR の経路につながっています。
[捕捉した強度の `%v` と登録 net の force/release](docs/notes/strength-format-execution.ja.md)は、完全な区間と、既存のビットごとの所有者を使います。
[native FST 出力](docs/notes/fst-execution.ja.md)を `--wave=<file>.fst` で実行でき、VCD と対象選択・時刻・dump 制御を共有します。圧縮 block 単位の緩い容量制限のため、最終ファイルのバイト数は指定値を超える場合があります。

比較では、必要な標準の部分集合、拡張、外部インターフェースを分けて対応付ける必要があります。
保留した拡張、広い `with`・文字列 streaming の代入先、event の代入は文書化した判断を保ちます。

<a id="p1-の合格条件"></a>

### P1 の完了条件

[TEST_SUITE](docs/spec/TEST_SUITE.ja.md) と [P1_SCOPE](docs/spec/P1_SCOPE.ja.md) が正本です。
**Icarus Verilog 拡張である `wire real` への対応は、P1 の必須条件に含めません。
この拡張への依存が確認されたケースは、未サポートであっても P1 の達成を妨げません。**
標準の`real`関連機能は既存の範囲を保ち、クラッシュ・ハング・内部エラーは引き続き失敗として扱います。
[分類と確認記録](docs/notes/p1-wire-real-exception.ja.md)を参照してください。
保存した合格率・必須一覧・7 晩の fuzz 条件には成功の証拠があります。
測定日・母集団・参照ビルドは[検証件数の記録](docs/VALIDATION_COUNTS.ja.md)に分けています。
最終の [M8](docs/GLOSSARY.ja.md#m8) 判定では、対象版の両 OS 比較、必須テスト、直近 7 回の正式 nightly fuzz を
照合しました。人による確認 145 件は P7 以降に行います。

#### 完了条件ごとの進捗

**P1 は完了しました。** 下表の各行は、保守者が選んだ版 `241e6aaf` で測ったもので、2026-11-15 に保守者が
条件を満たしたと判定しました。過去の条件の記録は
[counts.json](docs/counts.json) と[検証件数の記録](docs/VALIDATION_COUNTS.ja.md)にあります。
[M8 の報告](docs/notes/p1-m8-report.ja.md)に証拠をまとめています。

| 完了条件 | P1 完了時の記録 | 状態 |
| --- | --- | --- |
| sv-tests のシミュレーション成功数が、Linux・macOS 両方で固定版 Icarus 以上 | 344 件中、Linux は kirimasim 253 / Icarus 211、macOS は kirimasim 253 / Icarus 210（2026-11-14（UTC）の定時の夜間実行、`241e6aaf`）。条件用の参照は Icarus 14.0 devel `04cc493` | `241e6aaf` で達成 |
| 固定した独自 RTL 母集団 1,466 件の 90% 以上が成功 | `241e6aaf` の macOS と Linux、その夜間実行で 1,456 件成功（99.3%）、未対応 10 件。固定母集団は変更なし | `241e6aaf` で達成 |
| 規定の後続フェーズ除外を適用した P1 必須テストの全件成功 | [必須一覧](docs/spec/TEST_SUITE.ja.md#必須テストの一覧)は、`241e6aaf` の dev の 13,858 件の中で Linux と macOS の両方で全件成功し、その CI もすべてのジョブが成功。`cb/input_sample_1step` は成功。P5 に移した [`context_resume_thread`](tests/context/dpi_resume_thread.cpp) は P5.2 で追加済みです | `241e6aaf` で達成 |
| 試行回数 100 倍の正式 nightly fuzz を 7 回連続で実施し、高速な値演算と参照実装に不一致がないこと | 2026-11-14（UTC）までの定時実行 19 夜で差なし（最後は `241e6aaf`）。直近 7 回を読んだ | `241e6aaf` で達成 |
| Icarus Verilog 13.0 と比べる固定した 188 プローブの一覧（`real_net` と `dense_udp_coverage` はソースのハッシュで対象外） | `241e6aaf` での比較、[Linux](docs/measurements/2026-11-14-wsl2/icarus13-closed-exit-linux-241e6aaf.json) と [macOS](docs/measurements/2026-11-14/icarus13-closed-exit-macos-241e6aaf.json)：一覧の検査を含めて両方で exit 0。残る 186 件に必須範囲の差はなく、参照側の不一致は同じ 25 件 | 満たす（2026-11-15 に判定） |
| 閉じた一覧の機構が行列テストを通り、[P1 対応表](docs/P1_SUPPORT.ja.md)に説明がある | 行列テストは CI で成功。[証拠の一覧](docs/notes/p1-m8-report.ja.md#名前を挙げた機構) | 満たす（2026-11-15 に判定） |
| 参照側の不一致 25 件それぞれの根拠の明記 | [文書にして](docs/notes/p1-reference-mismatch-grounds.ja.md) 2026-11-07 に承認 | 満たす（2026-11-15 に判定） |
| 人の確認 145 件（[TEST_SUITE](docs/spec/TEST_SUITE.ja.md)） | P1 完了時の人による確認は 145 件中 0 件。保守者向けに AI の下見を用意した | P7 以降に実施 |

各行は独立した条件であり、言語全体を等分したものではありません。P1 の完了率は算出できません。
M8 の判定は 2026-11-15 に、`241e6aaf` での測定（[M8 の報告](docs/notes/p1-m8-report.ja.md)にまとめたもの）で
行いました。この更新で Icarus 14.0 の
機能一覧を再測定したわけではありません。

### テスト結果

CTest・固定母集団・機能プローブは数える単位が異なるため、合計を比べる前に[件数のFAQ](docs/FAQ.ja.md#プローブctest固定母集団の件数が違うのはなぜですか)を確認してください。

<!-- counts:begin -->
<!-- tools/readme_counts.py が docs/counts.json から書く。手で直さない。 -->

記録した dev 全体は **25,901 件中 25,901 件成功**、スキップ 0 件、失敗 0 件です。内訳は単体 1,738、suite 23,516（生成器 443）、ツール 443、SIR 出力 31、Context 28、CLI・イベント回数 145 件です。P7 以降に行う人による照合 145 件のうち、完了は 0 件です（TEST_SUITE.md「人の抜き取り」）。
<!-- counts:end -->

上記の dev テスト件数は [2026-12-17 のローカル検証](docs/VALIDATION.ja.md#p7-checks)（`8ebbc67a0c9c`）の記録です。外部テストは別に集計しています。

- [sv-tests](docs/VALIDATION_COUNTS.ja.md)（2026-12-19）は Linux・macOS ともに 344 件中 269 件に合格しました。
- [UVM 2020.3.2 の夜間実行](https://github.com/kurochan001/kirimasim-uvm-tests/blob/5a58097a7837917db97dfefd4899d87418aa3cdd/README.ja.md)（2026-12-17、kirimasim `00e538d1`、試験群 `6be5a23`、DPI 無効）では **2,826 件中 2,277 件（80.6%）** が期待値と一致しました。内訳は実行結果の一致 2,178 件、期待どおりの拒否 99 件です。不一致 379 件の内訳はライブラリ実装 314 件、規格解釈 65 件です。未対応 170 件には DPI 必須の 61 件を含みます。[最新の夜間結果](https://github.com/kurochan001/kirimasim-uvm-tests/blob/results/README.ja.md)で分類と実行条件を確認できます。

releaseは既定のイベント上限の検査が1件多くなります。local CIは、pushの前に毎回
dev・release・ASan・UBSan、静的規則、format、clang-tidy（LLVM 23）を検査します。
マシンごとの日付付きの実行は[検証件数の記録](docs/VALIDATION_COUNTS.ja.md)にあります。
suiteにスキップはありません。これらは日付付きの外部比較とは別の結果です。
元seedと混合後seedの区別、corpusの引継ぎと現在のバイナリによる再評価も検証ガイドに記載しています。
再現方法・限界は[検証ガイド](docs/VALIDATION.ja.md)、日時・条件付きの速度・メモリ測定は
[ベンチマーク](docs/BENCHMARKS.ja.md)にあります。
コード・テスト・文書の行数は、日付つきのコミットについて[プロジェクトの規模](docs/PROJECT_SIZE.ja.md)に記録しています。

## ビルド

必要なものは CMake 3.28 以上、Ninja、Python 3.10 以上、libffi のビルドに使う `make`、C++23 compiler です。
GCC 13 以上、Clang 18 以上と libc++ 18 以上、Clang 19 以上と libstdc++ 13 以上、
または Apple clang 17 以上（Xcode 26）を使います。Clang 17/18 と libstdc++ の組では slang を C++23 として
ビルドできません。Linux・macOS に対応します。

最初の構成で固定版の slang、GoogleTest、standalone libfst、Z3、libffi 3.8.2（DPI-C 用）を取得します。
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
（[ユーザーマニュアル](docs/USER_MANUAL.ja.md#ci-でリリースを使う)）。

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

**[P7 完了時の測定](docs/measurements/2026-12-19/p7-exit/README.ja.md)（2026-12-19）。** Apple M5 Max で、Ibex の 4 値 native は **Icarus の 4.98 倍**でした。2 値 native は 1 スレッドの Verilator に対し、Ibex で **1.0416%**、CVA6 で **0.4010%** でした。固定 25 回路の VM 比は幾何平均で 1.230 倍です。UVM 2020.3.2 の SPI はテスト 1 本あたり、ソースから 0.635〜0.669 秒、保存 SIR から 0.343〜0.398 秒でした。

**CVA6 の 1,051,805 サイクル完走。** スレッド数による差はありませんでした。1〜8 スレッドの中央値は 211.8〜213.1 秒です。独立したテストに合計 4 スレッドを使う場合は、4 プロセスを同時に走らせると最も多くのテストが完了しました。

[![1 スレッドで 211.81 秒、8 スレッドで 212.40 秒。1 スレッドずつ 4 本並行すると毎時 59.79 本を完走。](docs/diagrams/p7-cva6-exit.ja.svg)](docs/measurements/2026-12-19/p7-exit/README.ja.md)

<details>
<summary>以前の測定と比較</summary>

**CVA6 と Ibex の CoreMark（2026-12-13）**　CVA6 の合成ビューでは、循環する処理も個別に生成できるようになり、2 値 native の実行時間が **327.69 秒から 228.43 秒に短縮**しました（30.29% 減）。アイランド内の評価のうち、生成コードで実行した割合は 51.16% から 91.56% に上がりました。

| 2 値 native | 変更前（`ea3dbd31`） | 変更後（`1dfb0c6b`） | Verilator 5.054、1 スレッド | 変更後の Verilator 比 |
| --- | ---: | ---: | ---: | ---: |
| CVA6 | 327.69 秒 | 228.43 秒 | 0.8657 秒 | **0.3790%** |
| Ibex | 9.89 秒 | 9.60 秒 | 0.1023 秒 | **1.0655%** |

いずれもキャッシュを準備して 5 回実行した中央値です。Ibex では変更前からアイランド内の全処理が生成コードで動いていました。変更前後の実行時間の範囲は重なり、サイクルあたりの命令数もほぼ同じです。[測定条件と Ibex の 4 値の結果](docs/BENCHMARKS.ja.md#p15-coremark-2026-12-13)

**CVA6 の並列実行速度（2026-12-17）**　2 値 native で CoreMark の冒頭 20,000 サイクルを測ると、1 スレッドが最速でした。Apple M5 Max で各条件を 5 回測った中央値は **1 スレッドで 4.472 秒**、**8 スレッドで 4.800 秒**でした。全 40 回の出力が一致しました。[測定条件とデータ](docs/measurements/2026-12-17/p7-cva6-threads/README.ja.md)

[![CVA6 の冒頭 20,000 サイクルで、2〜8 スレッドの速度は 1 スレッドの 0.932〜0.950 倍でした。](docs/diagrams/p7-cva6-threads-short.ja.svg)](docs/measurements/2026-12-17/p7-cva6-threads/README.ja.md)

<details>
<summary>CVA6 の CoreMark 完走時の比較（1,051,805 サイクル、探索的測定）</summary>

各スレッド数で 1 回ずつ測りました。全条件で開始時の負荷が上限を超えていたため、スレッド数だけの影響は判断できません。

[![高負荷時の CVA6 の探索的測定。1 スレッドで 298.9 秒、8 スレッドで 366.1 秒でした。](docs/diagrams/p7-cva6-threads.ja.svg)](docs/measurements/2026-12-17/p7-cva6-threads/README.ja.md)

</details>

**SPI の UVM 回帰試験（2026-12-17）。** Apple M5 Max 上で `8ebbc67a0c9c` を使い、`spi_avip` 全 5 試験でソースと保存 SIR の標準出力が一致しました。各試験の中央値は**ソースから 0.620〜0.652 秒**、**保存 SIR から 0.299〜0.332 秒**で、保存は 0.569 秒です。10 条件の中央値はそれぞれ [12 月 12 日の W5 の測定値](docs/BENCHMARKS.ja.md#p7-spi-avip)の 0.681〜0.724 倍でした。[測定結果とカバレッジの計測コスト](docs/BENCHMARKS.ja.md#p7-g6)

**Ibex / CoreMark（2026-12-12）**　Apple M5 Max で、kirimasim [`2e638711`](https://github.com/kurochan001/kirimasim/commit/2e6387111581c5741685d76d24c0697f3fd941fc) と Xezim 0.11.7 の開発版 [`d79a26a4`](https://github.com/aionhw/xezim/commit/d79a26a4fd0fb48aadbe785d97dae6566129713f) を含む 7 条件を測定しました。全条件で 5 つの CRC が一致し、433,198 サイクルで完走しました。

- **4 値**　Xezim は **4.7916 秒**、kirimasim native は **9.6961 秒**でした。Xezim は native の 2.02 倍、native は既定の VM の 2.35 倍、Icarus Verilog 14.0 devel の 4.99 倍の速さでした。
- **2 値**　kirimasim native の速度は、単一スレッドの Verilator 5.054 の **1.065%** でした。

[![Ibex 上での CoreMark 1 反復の完走時間の中央値。4 値は Xezim 0.11.7 dev 4.7916 秒、kirimasim native 9.6961 秒、kirimasim VM 22.7817 秒、Icarus 14.0 devel 48.4059 秒。2 値は Verilator 5.054 0.1015 秒、kirimasim native 9.5343 秒、kirimasim VM 23.0442 秒。](docs/diagrams/ibex-coremark-2026-12-12.ja.svg)](docs/BENCHMARKS.ja.md#p7-ibex-2026-12-12)

設計のビルドを済ませてから、プロセスの起動から終了までを各条件で 7 回測り、中央値を取りました。[測定条件と各方式の秒数](docs/BENCHMARKS.ja.md#p7-ibex-2026-12-12)

**固定 25 回路（4 値、2026-12-12）**　規定回数と 1 回の実行時間を各 5 回測り、中央値の差を回路ごとに比較しました。速度比は各行の比較対象を 1 倍とした幾何平均です。生成 C++ が呼ばれたのは 14/25 回路です。Xezim との比較では出力が一致しなかった `gate_udp` を除きました。

| 比較対象（4 値） | 回路数 | native が高速な回路数 | native の速度比 | VM の速度比 |
| --- | ---: | ---: | ---: | ---: |
| kirimasim VM | 25 | 22 | 1.24× | 1.00× |
| Icarus 14.0 devel | 25 | 25 | 2.75× | 2.22× |
| Xezim 0.11.7 dev | 24 | 19 | 3.94× | 3.18× |

[回路ごとの比較図と秒数](docs/BENCHMARKS.ja.md#p7-daily-2026-12-12) · [過去の 25 回路の測定](docs/BENCHMARKS.ja.md#v030-native-vm) · [Linux での Lyra を含む比較](docs/BENCHMARKS.ja.md#ibex-coremark-linux-lyra-single-unit)

</details>

## 貢献

現在受け付けるのは**仕様提案と Issue**です。質問・初期の案は
[Discussions](https://github.com/kurochan001/kirimasim/discussions)へお願いします。PR は無効です。
[貢献方法](CONTRIBUTING.ja.md)、[行動規範](CODE_OF_CONDUCT.ja.md)、[セキュリティ](SECURITY.ja.md)を参照してください。
商用シミュレータの結果は使用・受け入れをしません。[比較方針](docs/FAQ.ja.md#商用シミュレータでも確認していますか)を参照してください。

## ドキュメント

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
