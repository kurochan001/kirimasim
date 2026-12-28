# 検証件数の記録

[English](VALIDATION_COUNTS.md)

以下の結果にはそれぞれ測定日と母集団があり、合計を1つの対応率にまとめられない理由は[件数のFAQ](FAQ.ja.md#プローブctest固定母集団の件数が違うのはなぜですか)で説明しています。

[counts.json](counts.json) に保存した最新の記録を、測定日・母集団ごとに示します。
以下の元の 95 プローブは 2026-10-27 の結果です。後の機能範囲は[現行の対応表](P1_SUPPORT.ja.md)と
[11月19日の固定版での188プローブの比較](measurements/2026-11-19/slang-e81bcd25-probes.json)を参照してください。
これらのデータは言語全体の完成率を表しません。リポジトリの CTest 件数は、外部比較と独立して変わり得ます。
ゲートの規則・版・再現方法は[検証ガイド](VALIDATION.ja.md)にあります。
[12 月 21 日の開発版の検証結果](VALIDATION.ja.md#main-2026-12-21)に、ローカル CI、GitHub Actions、組み合わせ試験の結果を記載しています。

[12 月 17 日のローカル検証](VALIDATION.ja.md#p7-checks)では `8ebbc67a0c9c` で dev の 23,991 件すべてに合格しました。12 月 16 日の sv-tests は両 OS で 344 件中 261 件に合格しました。以下の 11 月の測定は過去の記録です。


2026-11-01 UTC の Linux/macOS の sv-tests 測定は
[Nightly run 41355215502](notes/nightly-repair-2026-11-02.ja.md)によるものです。
両 OS の実際の成功数が 244 から 252 に増えたため、同 run の件数照合が失敗していました。

下の必須テストの行は測定時点のフェーズ名を使っています。[現行のフェーズ対応](notes/p3-p7-roadmap-revision.ja.md)を参照してください。

<!-- counts:begin -->
<!-- tools/readme_counts.py が docs/counts.json から書く。手で直さない。 -->

| 合格条件 | 記録した結果 | 測定時の達成状況 |
| --- | --- | --- |
| [sv-tests](https://github.com/chipsalliance/sv-tests) のシミュレーションテスト（固定コミットの手書きテスト344件）のパス数が、Linux・macOSの両方でIcarus Verilog以上 | Linux：kirimasim 313件、Icarus Verilog 211件。macOS：kirimasim 313件、Icarus Verilog 210件（14.0 devel、04cc493。合格条件で指定されたバージョンを各OSでビルド） | 達成 |
| 独自RTLテスト群（1,466件、対象リスト固定）のパス率90%以上 | 1,466件パス（100.0%）、0件失敗、0件は未対応構文の診断で終了 | 達成 |
| 必須テスト（P4が必要な1件を除く）の全件パス | 全件パス | 達成 |
| 高速な値演算と参照実装（`valsem`）の比較で不一致がないこと：試行回数100倍のナイトリーファジングを7晩連続でパス | 7晩連続でパス（2026-10-27まで） | 達成 |
| Icarus Verilog 13.0 と比べる固定したプローブの一覧（[P1_SCOPE](spec/P1_SCOPE.ja.md)）。承認済みの除外はソースのハッシュで指定 | 過去の95プローブ：P1評価対象94、対象外1件（`real_net`）。参照が通る生の差は6/6件、必須範囲の差は5/5件、参照不一致は4/7件（13.0 stable/14.0 devel）。観測結果は不変で、有限プローブだけでは全機能の網羅を示さない | 未達 |

kirimasim の外部 sv-tests は Linux が 2026-12-28、macOS が 2026-12-28、母集団は 2026-12-26、Icarus のプローブは 2026-10-27 に測ったもので、右の 2 列の Icarus Verilog と Verilator の数は 2026-10-17 に、その日の main からビルドして測ったものです。nightly の実行が sv-tests と母集団を測り直し、これと違えば失敗します。

2026-12-28 から、sv-tests では kirimasim にマクロ `UVM_NO_DPI` を渡します。sv-tests の runner が Verilator に渡すのと同じです（[TEST_SUITE](spec/TEST_SUITE.ja.md)）。渡さないと、UVM のテストは、sv-tests のどの C ファイルも定義していない UVM ライブラリの関数で止まり、合格は両方の OS で 276 件でした（2026-12-26）。

| テスト群 | テスト数 | kirimasim | Icarus Verilog | Verilator |
| --- | --- | --- | --- | --- |
| このリポジトリのテスト（CTest、dev の構成） | 32,089 | 32,089件パス、0件スキップ | — | — |
| [sv-tests](https://github.com/chipsalliance/sv-tests) のシミュレーションのテスト | 344 | 313 | 213 | 321 |
| 独自テストスイートのP1評価対象テスト群 | 1,466 | 1,466 | 1,274 | 1,329 |

テスト種別ごとの件数：ユニットテスト（GoogleTest）1,958、`tests/suite/` 29,211（`tools/` の557個のテストジェネレータで生成）、ツール 536、`tests/dump_sir/` 35、状態とContext 28、コマンドラインとイベントカウント 321。

P1対象外：`real_net` — Icarusのwire real拡張への依存を確認。P1では任意。方針確認日2026-11-01。過去の観測の範囲分類だけを見直し、再測定やPASSへの変更はしていません。
<!-- counts:end -->

`python3 tools/readme_counts.py update` で、両 README と本書の両言語版を同期します。
実際に再測定した入力だけを渡し、外部の過去の件数を現在のビルド件数で置き換えないでください。
`check` は 4 文書すべてを検証します。[旧 README](history/README_2026-11-01.ja.md)には、
文書整理前の表をそのまま保存しています。

## WSL2 上の Linux（2026-11-12）

WSL2 上の Linux で、`7dba044c` の dev 構成をビルドして実行しました。
**CTest 13,730 件中 13,730 件が成功**し、スキップ 0 件、失敗 0 件、所要時間は 1,010.5 秒です。
ビルドの警告は 0 件で、警告はエラーとして扱い、カーネルの深い検査（`KIRIMASIM_DEEP_CHECKS`、dev のプリセットの設定）は
有効でした。既存の `build/dev` で変わった部分だけをビルドし直し（slang の固定版 `6fbb158f` は変わっていません）、
構成とビルドに 59 秒かかりました。`tools/readme_counts.py check` はこの実行のビルドツリーと JUnit ファイルを受理し、
総数・成功数・スキップ数・種類ごとの件数は上の記録済みの dev の件数と同じでした。
コマンドと結果は[機械可読の記録](measurements/2026-11-12-wsl2/dev-ctest.json)にあります。

- **環境：** AMD Ryzen 9 7950X（WSL2 上で論理 CPU 32 個）、110 GiB、WSL2 上の Ubuntu 24.04.4 LTS、
  カーネル 6.18.58.1（下の以前の実行では 6.18.54.1）、glibc 2.39、x86-64。このマシンの `c++` と `cc` のとおり、
  C++ は Ubuntu clang 20.1.8、C は GCC 15.2.0 でビルドします。CMake は 4.2.1 です。
- **この実行に含まれないもの：** release・asan・ubsan の各プリセット、`tools/local_ci.py` の静的検査・clang-format・
  clang-tidy、sv-tests、P1 の母集団、Icarus のプローブ、ファジング、速度の測定。この実行はこれらについて何も示しません。
- **local CI 全体（2026-11-12 開始）：** この実行の後、`tools/local_ci.py --llvm-bin /usr/lib/llvm-22/bin` は、
  `7dba044c` にドキュメントのコミットを 1 つ載せた状態で、すべての段階に通りました。dev・release・asan・ubsan の
  各プリセット、静的検査、LLVM 22.1.8 の clang-format と clang-tidy です（合計 6,491 秒）。
- **このマシンでの以前の実行：**
  - 2026-11-08、`33cee3fa`：dev の CTest 13,618 件中 13,618 件が成功
    （[記録](measurements/2026-11-08-wsl2/dev-ctest.json)）。その後、`tools/local_ci.py --llvm-bin /usr/lib/llvm-22/bin`
    が、このコミットにドキュメントのコミットを 1 つ載せた状態で、すべての段階に通りました。dev・release・asan・ubsan の
    各プリセット、静的検査、LLVM 22.1.8 の clang-format と clang-tidy です（合計 7,968 秒）。
  - 2026-11-07、`60c26d7c`：dev の CTest 12,581 件中 12,581 件が成功
    （[記録](measurements/2026-11-07-wsl2/dev-ctest.json)）。同じ日に、`bf081ac5` にドキュメントのコミットを
    1 つ載せた状態で、local CI 全体がすべての段階に通りました（合計 6,839 秒）。
- **このマシンの asan プリセット：** 2026-10-30 に、`cc` と `c++` が GCC と Clang のまま、asan のビルドが
  「linked against incompatible ASan runtimes」で止まりました。それ以来 `build/asan` は `clang` と `clang++` で
  構成されており、上の 3 回の local CI のすべてでビルドとテストが通りました。
