# kirimasim ドキュメント案内

[English](README.md) · 日英で食い違う場合は英語版を正本とします。

[オープンソースツールと認められた用途](OPEN_SOURCE_TOOLS.ja.md)

P1は11月15日に `241e6aaf` で完了と判定しました。0.7.6 は通常、第1層の4状態 VM で実行します。`--tier=native` で対応する RTL を生成した C++ で実行できます。P2 は SIR v1 と実行カーネルとの境界を確定し、P3 は 0.3.0 で Ibex/CoreMark の両目標を達成しました。0.4.0 で完了した P4 では、生成した C++ と VM が待機をまたいで動き、条件を満たす静的アイランドを融合して評価します。0.5.0 で完了した P5 では、UVM、DPI-C、制約付きランダム化、並行アサーション、機能カバレッジ、cocotb が使う VPI が加わりました。0.6.0 で完了した P6 では、`trireg` ネット、パルスの制御を含むモジュールパス、負の制限を含むタイミングチェック、パスとチェックの VPI、`$sdf_annotate` が加わりました。0.6.1 では、P6 の埋め込みの計画から、設計を SystemVerilog のホスト向けの DPI-C のライブラリにする `kirimasim lib-create` が加わりました。[埋め込みの計画](notes/p6-embedding-plan.ja.md)・[P6 受け入れの記録](notes/p6-acceptance-execution.ja.md)・[P5 終了の記録](notes/p5-exit.ja.md)・[P4 完了時の記録](notes/p4-exit.ja.md)・[P3 完了時の実測](BENCHMARKS.ja.md#p3-performance-targets)・[公開時の検証](VALIDATION.ja.md)・[P2 完了時の検証](notes/p2-runtime-review.ja.md)・[P1完了報告](notes/p1-m8-report.ja.md)・[変更履歴](../CHANGELOG.ja.md)

0.7.6 の[導入手順](USER_MANUAL.ja.md#ビルドとバージョンの確認)、[設計照会](USER_MANUAL.ja.md#階層を調べる)、[並列実行](FAQ.ja.md#does-it-use-more-than-one-thread)、[コードカバレッジ](USER_MANUAL.ja.md#code-coverage)を確認できます。[P7 の検証](notes/p7-exit.ja.md)と [main の未リリースの変更](../CHANGELOG.ja.md)は別に記録しています。


固定188プローブでは11月19日のslang更新で密なUDPの例が通り、devビルドで187件を評価しました。必須範囲の不足は0件、対象外は `real_net` のみです。[プローブの比較](measurements/2026-11-19/slang-e81bcd25-probes.json)

**0.7.6 の新しい点**

| 変更 | 読むところ |
| --- | --- |
| 複数回の実行結果からカバレッジを集計 | [カバレッジの集計](USER_MANUAL.ja.md#merge-coverage) |
| 発生箇所ごとのエラーの確認 | [シミュレーション結果](USER_MANUAL.ja.md#終了コードの読み方) |
| テストベンチの高速化 | [高速化の記録](SPEEDUPS.ja.md#075-から-076-へ) |
| インクルードの探索順と modport のインポート | [変更履歴](../CHANGELOG.ja.md) |

0.7.5 の新しい点：

| 変更 | 読むところ |
| --- | --- |
| 制約付きの `randomize()` の命令数が、100 分の 1 から 1,600 分の 1 に | [ランダムな値](SPEEDUPS.ja.md#ランダムな値) |
| 制約の中の関数と配列、ランダムな配列と構造体 | [RANDOMIZE_SPEC](spec/RANDOMIZE_SPEC.ja.md) |
| プロパティのクロックに書く任意のイベント制御と、プロパティで読むキューの要素 | [機能の一覧](P1_FEATURES.ja.md#並行プロパティのクロック)、[ASSERTION_COVERAGE_SPEC](spec/ASSERTION_COVERAGE_SPEC.ja.md) |
| DPI-C の構造体の引数 | [RUNTIME_ABI](spec/RUNTIME_ABI.ja.md) |
| そのほかと、直したバグ | [変更履歴](../CHANGELOG.ja.md) |

0.7.4 の新しい点：

| 変更 | 読むところ |
| --- | --- |
| ネイティブ実行が数倍速くなった | [速くするためにしたこと](SPEEDUPS.ja.md)、[P15 の終了記録](notes/p15-exit.ja.md) |
| 任意のクロック、複数のクロック、手続きの中で動くアサーションと、チェッカー | [機能の一覧](P1_FEATURES.ja.md#並行プロパティのクロック)、[P16 の終了記録](notes/p16-exit.ja.md) |
| VPI で読める、設計の文、型、クラス、アサーション、接続 | [VPI の仕様](spec/VPI_SPEC.ja.md) |
| `inspect --schematic` が書くモジュールのグラフ | [照会のモデル](spec/INTROSPECTION_SPEC.ja.md) |
| そのほか | [変更履歴](../CHANGELOG.ja.md) |

0.7.3 の新しい点：

| 変更 | 読むところ |
| --- | --- |
| macOS のアーカイブの実行ファイルを、実行の記録と ThinLTO で最適化 | [測定結果](notes/release-pgo-proposal.ja.md)、[同じものを作る手順](DEVELOPMENT.ja.md#開発用の作業環境を準備する) |
| 最上位モジュールのパラメータを上書きする `-G<名前>=<値>` | [パラメータの上書き](USER_MANUAL.ja.md#最上位モジュールのパラメータの上書き) |
| そのほか | [変更履歴](../CHANGELOG.ja.md) |

0.7.2 の新しい点：

| 変更 | 読むところ |
| --- | --- |
| Ibex の組み合わせ回路のネイティブ実行で、ホストの命令数が 35% 減少 | [静的アイランドの動き](ARCHITECTURE.ja.md#static-islands)、[測定結果](BENCHMARKS.ja.md#ibex-2026-12-23) |
| `--report-tier` の `fused_evals` | [ティアのレポートを読む](USER_MANUAL.ja.md#read-the-tier-report) |
| `always @*` を依存の順に実行 | [結果が変わったとき](USER_MANUAL.ja.md#always-star-order) |
| VPI からの配列の読み書き | [プラグインの例](USER_MANUAL.ja.md#vpi-プラグインから配列を読む) |
| `--logfile` | [出力の取得](USER_MANUAL.ja.md#出力と統計の取得) |
| そのほか | [変更履歴](../CHANGELOG.ja.md) |

目的に合わせて読む資料を選んでください。計画に載るインターフェースが実装済みとは限りません。
再現するときは実行ファイルの`--version`を保存します。[FAQ](FAQ.ja.md)・[用語集](GLOSSARY.ja.md)から調べ、
[機能例](P1_FEATURES.ja.md)で実行できます。

調べたい問いから、根拠となる資料を選べます。

| 調べたいこと | 最初に読む資料 | 確認する点 |
| --- | --- | --- |
| デザインをビルド・実行・調査するには？ | [ユーザーマニュアル](USER_MANUAL.ja.md)、[不具合調査](DEBUGGING.ja.md) | コマンド、入力、失敗する段階 |
| 現在実行できるソースの形は？ | [P1対応機能](P1_SUPPORT.ja.md) | 型、記憶域、選択方法、実行する文脈の制限 |
| 使えるコマンドラインオプションは？ | [リファレンスマニュアル](REFERENCE_MANUAL.ja.md) | 受理する書式、既定値、未実装の指定 |
| 合意済みの動作は？ | [詳細仕様](spec/) | 承認状態と有効な改定 |
| ある実行で確かめた内容は？ | [検証ガイド](VALIDATION.ja.md)、[件数の記録](VALIDATION_COUNTS.ja.md) | 版、測定日、母集団、参照版 |
| プロジェクトの規模は？ | [プロジェクトの規模](PROJECT_SIZE.ja.md) | `8ebbc67a0c9c` での集計と再現方法 |
| 提案は実装済み？ | [ノート](notes/)と、そこからリンクする対応機能一覧 | 提案中・承認済み・実装済みの区別 |
| 関連リポジトリのどの版を組み合わせればよい？ | [一緒に動かした版](COMPATIBILITY.ja.md) | 各リポジトリが最後に動かしたコミットまたはタグ |

## kirimasimを使い始める

- **よくある質問を読む：** [FAQ](FAQ.ja.md)。現在の制限、対応するインターフェース、
  貢献方法などをまとめています。
- **用語の意味を調べる：** [用語集](GLOSSARY.ja.md)。構成、値、スケジューリング、
  テストに関する用語を説明します。
- **ビルドして最初のデザインを動かす：** [ユーザーマニュアル](USER_MANUAL.ja.md)。
  必要な環境、カウンタの例、入力、VCD、上限、トラブルシューティングを説明します。
  実行例のソースは[examples/user_manual](examples/user_manual/)にあります。
- **既存シミュレータのコマンドを移す：** [移行ガイド](PORTING.ja.md)。
  Icarus Verilog・Verilator・Lyraから移る際の入力指定、コンパイルと実行の手順、
  出力の比較、制限を説明します。
- **オプションや終了コードを調べる：** [リファレンスマニュアル](REFERENCE_MANUAL.ja.md)。
  受理する書式、既定値、実行時の動作、システムタスクの分類、未実装の指定をまとめています。
- **言語機能の例を探す：** [P1機能例](P1_FEATURES.ja.md)。
  独自のソース、コマンド、デザインの期待出力、機能ごとの制限を示します。

最初はユーザーマニュアルを読み、必要なら移行ガイドを参照し、個別の疑問は
リファレンスマニュアルで調べる順序を勧めます。

## デザインを実行できるか確認する

- **検証結果を再現して読む：** [検証・再現ガイド](VALIDATION.ja.md)。
  ローカルCI、参照実装、外部母集団、機能プローブ、負の対照、性能の根拠を区別します。
- [P1対応機能](P1_SUPPORT.ja.md)は実装済み機能の一覧です。ソースの形、型、記憶域の寿命、
  実行する場所まで確認してください。フロントエンドで受理しても、実行には未対応の場合があります。
- [P1の範囲](spec/P1_SCOPE.ja.md)は必要な対応範囲を定めます。完了に必要な要件であり、
  既に達成したという宣言ではありません。
- [2026-10-28のP1完了条件の監査](history/P1_CRITERIA_GAPS_2026-10-28.ja.md)は、
  その時点の残作業の評価です。
- [2026-10-30の組合せ不足の具体例](history/P1_COMBINATION_GAPS_2026-10-30.ja.md)は、
  event・ref・複合型・予約代入・streaming・入出力を組み合わせた境界を、自作34入力で確認した日本語の記録です。
- [2026-10-31のP1完了に向けた優先順位](history/P1_PRIORITIES_2026-10-31.ja.md)は、残る1つの完了条件を基準に残作業を並べ、保守者の判断を記録したものです。
- [Icarusとの比較](notes/icarus-13-comparison.ja.md)と
  [P1の進捗](notes/p1-icarus-progress.ja.md)は、測定した版、有限のテスト集合、差分、
  過去の区切りを保ちます。結果は記録した入力と版の範囲に適用します。
- [検証件数の記録](VALIDATION_COUNTS.ja.md)は、リポジトリの件数と外部比較を分け、測定日・参照版を保ちます。
- [状況の履歴](STATUS_HISTORY.ja.md)は、READMEに以前載せていた日付付きの区切り、
  プローブの件数、検証の記録を保ちます。現在の状況はREADMEにあります。
- [kirimasim を速くするためにしたこと](SPEEDUPS.ja.md)は、段階ごとに、時間のかかっていた処理、変更、効果、入った版を示します。
- [性能測定](BENCHMARKS.ja.md)は、測定した設計、環境、日付、再現コマンドを示します。
  処理回数と経過時間は別の観点です。
- [プロジェクトの規模](PROJECT_SIZE.ja.md)は、ライブラリごとのソース、テスト・道具・文書の行数と履歴を、
  日付つきのコミットについて、数えるコマンドとともに記録します。

失敗した場合は、ユーザーマニュアルの
[トラブルシューティング](USER_MANUAL.ja.md#トラブルシューティング)から始め、
[不具合調査ガイド](DEBUGGING.ja.md)でソースを最小化し、対応機能一覧を確認します。
調査ガイドにはSIRの確認方法と、意図的に失敗する実行例もあります。
[Issueフォーム](../.github/ISSUE_TEMPLATE/)に報告に必要な情報を示しています。

## kirimasimを開発・保守する

[P3〜P7 ロードマップ](notes/p3-p7-roadmap-revision.ja.md)は各段階と VM・native 混在時の試験を記録しています。0.7.0 の判定は[P7 の完了条件](notes/p7-exit-proposal.ja.md)と[完了記録](notes/p7-exit.ja.md)にまとめました。
[P5 計画](notes/p5-plan.ja.md)（P5 を開始した 2026-12-02 に書き、同じ日に承認）は、UVM の棚卸し（P5.0）から残りの VPI まで、マイルストーンごとの作業項目を、書くべき仕様、保守者の判断事項、P6 完了後も残る 145 件の照合とともに示します。

- [P8](notes/p8-design-introspection-plan.ja.md) は承認済みで、M1 の `kirimasim inspect` を 0.6.2 に収録しました。設計データベースの保存は M1b の予定です。[P8 への準備](notes/p8-preparation.ja.md)に G9 の名前表の検査を含みます。
- [P10](notes/p10-regression-outputs-plan.ja.md) は [kirimasim-regress](https://github.com/kurochan001/kirimasim-regress) が読む結果ファイル（M1）とカバレッジ出力（M2a、M2b）を実装済みです。M3 は提案中です。
- [P12 計画](notes/p12-code-coverage-plan.ja.md)は 2026-12-13 に承認され、0.6.2 に行・分岐・トグルのカバレッジを収録しました。式と FSM のカバレッジは 0.7.1、アサーションのカバレッジは 0.7.4 で加わりました。
- [Surfer 連携（P13）](notes/p13-waveform-viewer-plan.ja.md)の計画は承認済みです。[アサーションと言語機能（P16）](notes/p16-assertions-language-plan.ja.md)は完了しました。[終了記録](notes/p16-exit.ja.md)に、テストの本数、費用、未対応のまま残るものがあります。
- [VPI のオブジェクトモデル](notes/vpi-object-model-proposal.ja.md)は 2026-12-24 に承認されました。完了した部分とその結果は、同じ文書の表にあります。
- kirimasim-tests の[未対応を減らす計画](notes/unsupported-reduction-plan.ja.md)に、足りない形を進める順序と、新しいフェーズ P17 があります。その最初のマイルストーン [M1 の提案](notes/p17-m1-proposal.ja.md)は 2026-12-20 に承認され、同じ日に完了しました。アンパック配列の連結を扱う [M2 の提案](notes/p17-m2-proposal.ja.md)も、同じ日に承認され、完了しました。代入先としての代入パターンを扱う [M3 の提案](notes/p17-m3-proposal.ja.md)も、同じ日に承認され、完了しました。アンパック型のビットストリームキャストを扱う [M4 の提案](notes/p17-m4-proposal.ja.md)も、同じ日に承認され、完了しました。どこでも使える配列全体の値と、残りの単独の形を扱う [M5 の提案](notes/p17-m5-proposal.ja.md)も、同じ日に承認され、完了しました。
- [ほかのシミュレータのほうが進んでいる機能](notes/feature-gaps.ja.md)は、2026-12-24 に 0.7.2 を Icarus Verilog、Verilator、Lyra、Xezim と比べた記録で、承認された進める順序と、[0.7.6 での更新](notes/feature-gaps.ja.md#update-0-7-6)を含みます。最初に進めるのは、[UVM のテストを止めている書き方](notes/uvm-library-forms-proposal.ja.md)と[パラメータを上書きするオプション](notes/parameter-override-proposal.ja.md)の提案です。
- [仕組みと仕組みの間のバグを見つける](notes/composition-proposal.ja.md)は 2026-12-20 に承認されました。乱数で作ったプログラムを毎晩比べること、1 件ずつの修正を止める合図、足りない代入先を 1 つの段階で作ることを含みます。
  - [今後の課題](notes/composition-proposal.ja.md#今後の課題)では、ランダム試験、設計レビュー、段階 T 第 2 部、列挙型への `$cast` の進捗を追います。
- [VS Code でのデバッグ（P14）](notes/p14-integrated-debug-plan.ja.md)は 2026-12-23 に承認されました。その最初のマイルストーン [M0 の提案](notes/p14-m0-proposal.ja.md)は、作り込む前に回路図を測るもので、同じ日に承認されました。[結果](notes/p14-m0-measurements.ja.md)も参照してください。[M1 の提案](notes/p14-m1-proposal.ja.md)はモジュール単位の回路図を扱い、2026-12-24 に承認されました。M1 は 2026-12-26 に完了しました。[結果](notes/p14-m1-measurements.ja.md)も参照してください。
- [Python からのシミュレーション制御（P9）](notes/p9-simulation-control-plan.ja.md)と[チェックポイント（P11）](notes/p11-checkpoint-triage-plan.ja.md)は提案中です。

制約内の `$countones` に対応し、[SPI 転送試験](notes/p7-uvm-workloads.ja.md#再実行2026-12-11)で MOSI と MISO の照合が各 5 件成功しました。SPI の試験をもとに、[参照の走査を高速化](https://github.com/kurochan001/kirimasim/commit/c6069a4357c905048d8514a5a2cb1bc921a36f9b)し、[大規模な設計のカバレッジ出力を修正](https://github.com/kurochan001/kirimasim/commit/0e6d4da2f79310546eb9ac5f0339f830dbd56787)しました。[P7 の基準測定](notes/p7-uvm-baseline.ja.md)に W1〜W5 の背景を、[ベンチマーク結果](BENCHMARKS.ja.md#p7-spi-avip)に SIR の保存と再利用を含む 5 項目の測定内容をまとめています。

[テストベンチを native で動かす提案書](notes/native-testbench-proposal.ja.md)は、下見で分かった時間の使われ方を示します。フェーズ P18 の M0 として[測定を終えました](notes/native-testbench-m0-measurements.ja.md)。時間の多くはインタプリタの外にあったので、先にカーネルとインタプリタを速くしました。コード生成より先に、これを続けることを勧めています。それより後の段階は未承認です。

[P19 の計画案](notes/p19-simd-plan.ja.md)では、C++26 移行と独立に、単一信号内の SIMD 演算と変化検出を検討します。M0 では現行版の測定から始めます。

[P15 計画](notes/p15-fewer-events-plan.ja.md)は同期 RTL を対象とします。結果、代償、残っているものは[終了記録](notes/p15-exit.ja.md)にあります。[M0 の測定記録](notes/p15-m0-measurements.ja.md)と[実装状況](notes/p15-fewer-events-plan.ja.md)も参照してください。[2 状態の実行が Verilator より遅い原因と対策案](notes/two-state-verilator-gap.ja.md)は分析と提案で、まだ承認されていません。[フォーマル検証の証明でどれだけ省けるかの計数](notes/proven-facts-census-proposal.ja.md)は 2026-12-28 に承認され、まだ始めていません。[M5 の報告](measurements/2026-12-19/p7-exit/README.ja.md)で CVA6 の並列実行と独立したテストの処理量を測りました。

[P6 のスイッチレベルのモデル化、モジュールパス、タイミングチェックの計画](notes/p6-timing-plan.ja.md)（2026-12-05 に作成し、同日承認）は、P6 のうち待たずに始められる部分で、セルライブラリのパス、パルス制御、タイミングチェックを持つゲートレベルのネットリストと、電荷保持を扱います。[P6 の埋め込みの計画](notes/p6-embedding-plan.ja.md)（2026-12-06 に作成し、同日承認）は `lib-create` を扱います。設計の一部を、ほかのシミュレータが DPI-C で呼ぶライブラリにコンパイルし、4 値のポートを持つラッパーを生成します。[P4 以降の進め方のレビュー](notes/p4-onward-review-2026-11-29.ja.md)（2026-11-29 承認）は、P4〜P11 をまとめて見て、残っている速度差がどこにあるか、作業と承認の順序、計画の間の抜けを記載しています。そこから 3 つの提案書が出ています（いずれも 2026-11-29 承認）。P4 の[領域の 4 つの調査](notes/p4-region-censuses-proposal.ja.md)、P5.0 の[最小の UVM の前の棚卸し](notes/p5-uvm-inventory-proposal.ja.md)、P10 M1 の[結果ファイル](notes/p10-m1-proposal.ja.md)です。

[CONTRIBUTING](../CONTRIBUTING.ja.md)で参加とレビューの規則を確認し、
[開発者ガイド](DEVELOPMENT.ja.md)でソースからカーネルまでの実例と機能追加の手順を辿ってください。
[アーキテクチャ](ARCHITECTURE.ja.md)はライブラリの境界、依存の向き、共通の実行モデルを
説明します。エージェント向けのリポジトリ固有の規則は[CLAUDE.ja.md](../CLAUDE.ja.md)にあります。
2026-11-29 以降の作業を引き継ぐエージェントへの指示書は [HANDOFF.ja.md](../HANDOFF.ja.md) です。

詳細な契約は、変更する境界ごとに分かれています。

- **値と言語の実行順序：** [値の意味論](spec/VALUE_SEMANTICS.ja.md)、
  [スケジューラ](spec/SCHEDULER_SPEC.ja.md)、
  [未規定の動作](spec/UNSPECIFIED_BEHAVIOR.ja.md)。
- **中間表現とランタイム：** [SIR](spec/SIR_SPEC.ja.md)、[Runtime ABI](spec/RUNTIME_ABI.ja.md)。
- **利用者向けの機能：** [CLI](spec/CLI.ja.md)、
  [システムタスク](spec/SYSTEM_TASKS.ja.md)、[波形](spec/WAVEFORM.ja.md)。
- **検証：** [テストスイート](spec/TEST_SUITE.ja.md)、[性能](spec/PERFORMANCE.ja.md)、
  [PerfCountの保守手順](../tests/perf_counts/README.ja.md)、
  [期待値の監査](review/oracle_audit.ja.md)。
- **実行とインターフェース：** [設計照会](spec/INTROSPECTION_SPEC.ja.md)、[コード生成](spec/CODEGEN_SPEC.ja.md)、
  [乱数化](spec/RANDOMIZE_SPEC.ja.md)、
  [アサーションとカバレッジ](spec/ASSERTION_COVERAGE_SPEC.ja.md)、
  [ライブラリ出力](spec/LIB_EXPORT_SPEC.ja.md)、[VPI](spec/VPI_SPEC.ja.md)。
  これらの計画から指定を使う前に、実装状況を確認してください。

## 根拠と提案を読む

承認は意図する契約を決めるもので、実行対応の証明とは別であり、提案・承認・実装・検証の読み分けは[文書の状態のFAQ](FAQ.ja.md#document-states)で説明しています。

[notes/](notes/)には提案、承認の記録、実装の説明、調査報告があります。
提案の状態と、採用した仕様へのリンクを確認してください。ファイル名だけでは、
承認や実装済みとは判断できません。[measurements/](measurements/)は日付付きの生データです。
ソースの版、オプション、比較相手の版、結果の解釈は、対応する説明文書を参照してください。

現在使える動作は対応機能一覧、合意した契約は詳細仕様書、ある実行で確かめた内容は
測定記録で確認します。食い違いがあれば報告し、過去の観測をそのまま現在の契約にはしません。
古い段階名は[段階の対応表](notes/phase-renumbering.ja.md)で確認できます。

## 方針と文書の保守

[CHANGELOG](../CHANGELOG.ja.md)は利用者から見た動作の変更を記録します。
[セキュリティ](../SECURITY.ja.md)、[行動規範](../CODE_OF_CONDUCT.ja.md)、
[AI利用方針](spec/AI_POLICY.ja.md)、[ライセンス](../LICENSE)はそれぞれの方針を定めます。

英語版と日本語版を合わせて保守してください。機能一覧や契約の表全体を各ガイドへ複製せず、
正本へリンクします。根拠には測定日と版を付け、未確認の内容はその旨と確かめる方法を示します。
利用者に見えるソースやオプションの変更は関係するマニュアルにも反映し、
古い測定記録は当時の範囲を保ちます。


公開する説明文書は、CHANGELOG、日付付き監査、公開済みの投稿草稿も含め、英語・日本語の全文を維持します。
`X.md` と `X.ja.md` を対にし、相互の言語リンクを付け、本文だけでなく表・例・脚注・再現手順も翻訳します。
公開 Issue フォームは同じフォーム内に両言語を用意します。未追跡の非公開の引き継ぎ・草稿は対象外です。
コードの識別子、生の診断・出力、データの schema はそのまま保ち、両言語で説明します。
正式な法的文面は変えず、参照用の翻訳を明示して添えます。

README は現在の実装・制限・ビルドと実行の入口を中心にします。経緯や古い測定は、元の版・日付とともに
日英の履歴へ移します。`tools/readme_counts.py` で、README の現在の要約と
[日時付きの記録](VALIDATION_COUNTS.ja.md)を同期し、古い測定を現在のものと表示しないでください。

## 最近の実行記録

- [main の P7 検証と 0.6.2 配布確認](VALIDATION.ja.md#p7-checks)
- [SPI の UVM 実行時間とカバレッジの計測コスト](BENCHMARKS.ja.md#p7-g6)

### 以前の機能別の確認

- [単純な状態依存specify](notes/specify-state-execution.ja.md)：スカラーの`if`・`ifnone`。独自322入力を検査し、参照差は別に保ちます。
- [ネット全体への VPI 書き込み](notes/vpi-net-write-execution.ja.md)は当初の point net への deposit と登録済みネットの force/release を説明します。書き込み可能なネット全体と各ビットへの即時・遅延付き deposit は[遅延モードとネットのビット](spec/VPI_SPEC.ja.md#値遅延モード予定されたイベントp56-スライス-2)を参照してください。
- [明示クロック本体のclass操作](notes/class-clocked-execution.ja.md)：通常の信号トリガーでプロパティやメソッドを実行します。
- [native FST](notes/fst-execution.ja.md)：`--wave=<file>.fst`のバイナリ出力を復号して検査。viewer互換性と性能は未確認です。

- [ワイルドカード関数の依存](notes/wildcard-function-dependencies.ja.md)：実引数だけのトリガー、関数内のcontainer読み取り、保持するevent・object監視の境界。

各ノートでは、承認・実装・検証の時点を区別します。[公開mainの記録](notes/main-integration-2026-11-04.ja.md)で
統合状況を確認してください。有限の入力だけでP1全体の完了とは判定しません。
