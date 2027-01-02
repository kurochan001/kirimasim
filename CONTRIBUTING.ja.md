# kirimasim への貢献

[English](CONTRIBUTING.md) · 英語版が正本で、これはその日本語版です。食い違ったときは英語版に従います。

関心を持っていただき、ありがとうございます。0.6.0 で P6 が完了しました。スイッチレベルのモデル化、モジュールパス、タイミングチェック、SDF の注釈が加わりました。0.6.1 では、設計を SystemVerilog のホスト向けの DPI-C のライブラリにする `kirimasim lib-create` が加わりました。0.6.2 からバイナリのアーカイブを配布しています。0.7.0 で [P7 が完了](docs/notes/p7-exit.ja.md)しました。[開発状況とロードマップ](README.ja.md)

合意した変更を実装する保守担当者は、[開発者ガイド](docs/DEVELOPMENT.ja.md)で
実例と検証手順を確認してください。関係する契約は[ドキュメント案内](docs/README.ja.md)から探せます。

## 今受け付けているもの

今のところ、kirimasim が受け付けるのは**仕様の提案と Issue だけ**です。このリポジトリではプルリクエストの機能を止めているので、プルリクエストは作れません。共同作業者は `main` に push します。受け付ける範囲を広げるときは、このファイルと README でお知らせします。

受け付けるもの：

- **仕様の提案**：`docs/spec/` の下の文書の変更や追加。Issue のフォーム「Specification proposal」から。
- **不具合の報告**：Issue のフォーム「Bug report」から。
- **テストの期待値の誤りの報告**：Issue のフォーム「Expected value change」から。
- **機能の要望**：対応してほしい機能や SystemVerilog の構文。Issue のフォーム「Feature request」から。
- **議論**：GitHub Discussions で。質問は Q&A のカテゴリに、まだ具体的な提案になっていない考えは Ideas のカテゴリに。

受け付けないもの：

- **プルリクエスト**：このリポジトリでは機能を止めています。

Issue と議論には、IEEE 1800 の規格の本文、図、例のコードや、他の人が書いたコードを貼らないでください。勤務先の秘密の情報も含めないでください。節番号を示し、自分の言葉で説明し、最小の例は自分で書いてください。

Issue・コメント・Discussionsには、商用シミュレータの出力・診断を含めないでください。
ログ、画像、波形、添付ファイル、外部リンク、匿名化した抜粋・要約、第三者の結果も対象です。
報告のために商用製品を実行したり、他の投稿者へ実行を求めたりしないでください。
規格の条項番号と自作の例で説明し、実行証跡は[FAQの投稿方針](docs/FAQ.ja.md#may-i-include-commercial-simulator-output-or-diagnostics-in-an-issue)に従ってください。
4種類すべてのIssueフォームで、投稿前にこの方針を案内し、確認を必須にします。

### 仕様の提案が受け入れられたとき

kirimasim は仕様から実装します。提案が受け入れられたら、まずメンテナが `docs/spec/` の下の仕様を更新し、実装はその更新した仕様に従います。それらの変更から、提案の Issue にリンクします。

このファイルの残りは、共同作業者がリポジトリを変えるときに従う決まりです。

## AI ツールの利用

AI ツールは歓迎します。kirimasim のコードの大半は AI が生成しています。AI ツールがコミットを手伝ったら、`Assisted-by` のトレーラーでそう書いてください。

```text
Assisted-by: <ツール>:<モデルと版>
```

AI ツールに `Co-authored-by` は使わないでください。出した行のすべてに責任を持つのはあなたです。レビューし、テストし、説明できるようにしておいてください。[docs/spec/AI_POLICY.ja.md](docs/spec/AI_POLICY.ja.md) を見てください。

## 期待される結果を変える

既存の期待結果はテストの契約の一部であり、修正に独立した根拠とレビューが必要な理由は[期待値移行の説明](docs/GLOSSARY.ja.md#expectation-migration)で確認できます。

テストの期待値は、このプロジェクトにとっての正しい動作の定義なので、守られています。

- **既存の**期待値（`tests/perf_counts/expected.json` の項目、`tests/**/expected*`・`tests/**/*.expected`・`tests/**/*.stderr`・`tests/**/*.choice`・`tests/**/*.warnings`・`tests/**/*.stdout`・`tests/**/*.accepted` のファイルと合格の条件の一覧 `tests/gates/*.txt` の行、`:expected_stdout:` の行、`tests/suite/` の下のテストスイートの既存のファイルの本体）を変える・消す・緩める変更は、`src/` の下の実装の変更とは別の、**それだけのコミット**にしてください。既存のテストファイルの削除と名前の変更、飛ばしてよいテストの一覧 `tests/suite/skips.txt` にテストを足すことも同じです。コミットのメッセージに理由を書き、IEEE 1800 の節番号を示してください。CI は `main` に push された各コミットを 1 つずつ確かめます。
- ユニットテスト（`tests/unit/`）は、それが呼ぶコードと一緒に直してかまいません（関数の名前を変えたときなど）。CI は、変えたか消した `EXPECT_*`・`ASSERT_*` の行をすべて警告として並べ、レビューする人がアサーションを弱めていないかを確かめます。
- 新しいテストとその期待値を、実装と同じコミットで足すのはかまいません。レビューする人が、期待値の出どころを確かめます。
- CI は `tools/check_expected_change.py` でこれを検査します。

## コードの決まり

- kirimasim 本体は C++23 で、C++26 の機能は使わないこと。カーネルの公開ヘッダ（`src/kernel/include/`）は C++20 でコンパイルできること。
- `src/kernel/` と `src/vm/` では、`std::shared_ptr`、`dynamic_cast`、`std::function`、`getenv`、`typeid` を使わないこと。`src/` のどこでも、`std::unordered_map` と `std::unordered_set` には、同じ行か直前の行に `// kirimasim: unordered-ok <理由>` のコメントが要り、その走査の順が結果（front が作る SIR も含む）に影響してはいけません。`tools/check_banned.py` がこれを検査します。
- 大域状態を持たないこと。状態は Context（`kernel::Context`）が持ちます。`src/` では、静的またはスレッドの記憶域期間を持つ変数は `constexpr` か `constinit const` に限り、シングルトンも持ちません。決まりと少しの例外は [RUNTIME_ABI.md の 9 節](docs/spec/RUNTIME_ABI.ja.md)にあります。clang-tidy（`--experimental-custom-checks` 付き）と `tools/check_global_state.py` がこれを検査します。例外を足すには、人の承認と `tools/global_state_allowlist.txt` への 1 行が要ります。
- `src/driver/` の外では、環境変数、ロケール、時刻、外からの乱数シードを読まず、プロセスを終わらせず、プロセスの標準出力と標準エラーに書かないこと。`abort`、`std::terminate`、`assert` はどこでも呼びません。`tools/check_banned.py` がこれを検査します。
- ライブラリどうしの依存は、[docs/ARCHITECTURE.ja.md](docs/ARCHITECTURE.ja.md) に挙げた向きだけにすること。
- IEEE 1800 の規格の本文、図、例のコードを写さないこと。節番号を示し、動作は自分の言葉で説明してください。
- 他のシミュレータ（Icarus Verilog や Verilator など）のソースコードも、そのほかの GPL や LGPL のソースコードも、読んだり、写したり、移植したりしないこと。AI ツールにも読ませないでください。ツールの動作は、規格と、その出力だけから知ってください。
- よそから取り入れてよいのは考え方だけで、出典は、論文、公式ドキュメント、Issue の議論、人が書いた設計メモ（コードを含まないもの）に限ります。それらに引かれたコードは取り入れません。考え方を使ったときは、出所を書いてください。使う `docs/spec/` の節が出典を挙げ、長くなるメモは `docs/notes/` に（英語と日本語で）置きます。
- 上の 2 つの項目の例外は、[AI_POLICY.ja.md の「クリーンルーム」](docs/spec/AI_POLICY.ja.md#クリーンルーム) にある P15 のためのソースの調査だけです。保守者が承認して記録した範囲で、調査のセッションが Xezim のソースを読み、設計メモだけを渡します。コードは、そのメモから人が承認した仕様をもとに、別のセッションで書きます。
- テストも同じです。他のプロジェクトの Issue の再現コードやテストスイートを写さず、バグの内容から書き直してください。
- `clang-format`（リポジトリの `.clang-format`）で整形すること。
- コードのファイル（C++、CMake、Python、シェル、ワークフロー）は、先頭に（`#!` の行があればその次に）コメントの 2 行を置くこと。`Copyright (c) <年> The kirimasim Authors`（年はファイルを作った年）と `SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception` です。`tools/check_spdx.py` が確かめ、`--add` で書き込めます。テストのデータ（`.sv` や期待される出力）には置きません。先頭に 1 行足すと、期待される診断が示す位置がずれるためです。README のライセンスの節が、すべてのファイルを覆います。

## ビルドとテスト

```sh
cmake --preset dev
cmake --build --preset dev
ctest --preset dev                 # ユニットテスト、テストスイート、PerfCount
ctest --preset dev -L PerfCount    # 事象の回数の回帰の検査だけ
python3 tools/check_banned.py
python3 tools/check_global_state.py
```

release のビルドでは、`cmake --preset release` の後に `python3 tools/check_release_flags.py` も実行してください。`asan` と `ubsan` のプリセットは、同じテストをサニタイザ付きで実行します。`asan` は slang を mimalloc 無しでビルドします。mimalloc の確保した領域の中は、アドレスサニタイザから見えないためです。`tsan` のプリセットは、状態と Context のテスト（`tests/context/`、RUNTIME_ABI.md の 9.8 節）だけを、スレッドサニタイザ付きで、やはり mimalloc 無しでビルドして実行します。`dev`、`asan`、`ubsan`、`tsan` のプリセットは、C++ の標準ライブラリの範囲の検査（libstdc++ は `_GLIBCXX_ASSERTIONS`、libc++ は extensive の hardening モード）も、slang の分も含めて有効にします。範囲外の添字は、その場で実行を止めます。`release` のプリセットは有効にしません。

`fuzz` のプリセットは、libFuzzer のターゲット `kirimasim_fuzz_compile`（`tests/fuzz/`）を、アドレスサニタイザと未定義動作サニタイザ付きでビルドします。入力を 1 つの SystemVerilog のファイルとしてコンパイルし、設計を小さい上限の下で実行します。libFuzzer のある clang（Homebrew か apt.llvm.org の LLVM）が要ります。Apple の clang にはありません。slang は、release と同じく表明無しでビルドします。slang の表明の失敗は slang に報告するもので、fuzz で先に進むものではないためです。

```sh
CC=/opt/homebrew/opt/llvm/bin/clang CXX=/opt/homebrew/opt/llvm/bin/clang++ cmake --preset fuzz
cmake --build --preset fuzz
ctest --preset fuzz                # tests/suite/ のテストを 1 回ずつ
build/fuzz/tests/fuzz/kirimasim_fuzz_compile -max_total_time=600 <コーパスのディレクトリ>...
```

nightly の実行は、tests/suite/ と sv-tests を種にして 30 分 fuzz し、見つけたものを artifact に残します。

kirimasim 自身のコードは `-Wall -Wextra -Wpedantic` でビルドします。`tools/local_ci.py` と CI の clang のビルドと同じく警告を誤りにするには、configure に `-DKIRIMASIM_WERROR=ON` を付けてください。

CI が実行する検査（4 つのプリセット、release のフラグの検査、禁止の機能・SPDX・テストスイートのファイル・大域状態の検査、clang-format と clang-tidy、まだ push していない各コミットが既存の期待値を守っているかの検査、README の数の検査）を一度に実行するには：

```sh
python3 tools/local_ci.py
```

`main` に push するコミットで、事前に macOS 上で `tools/local_ci.py` を実行してください。GitHub は push とプルリクエストごとに Ubuntu 24.04 の 1 ジョブで方針とコミット範囲を検査します。変更が `ci.yml` に列挙した文書に限られる場合を除き、Clang 23 で dev の全試験を実行します。リリース前には公開候補で CI の全検査を手動実行してください。macOS と対応する最古のコンパイラも確認します。C++26 の下限候補 4 構成だけを検査する場合は、CI の `cxx26_only` を選択してください。

Nightly は毎晩 Linux でベンチマークと P1 の検査を行います。それ以外の検査は Nightly を手動実行し、`sanitizers`、`compilers`（C++26 を含む）、`fuzz`（macOS の sv-tests を含む）、`mutations` から選択します。変異試験の 7 日条件は `mutations` だけで検査します。

README の件数（このリポジトリのテスト、sv-tests、自前のテストスイートの P1 の母集団）は `docs/counts.json` から来ていて、`tools/readme_counts.py` がリポジトリの現在のテスト件数を各 README に、日時付きの測定全体を [VALIDATION_COUNTS](docs/VALIDATION_COUNTS.ja.md) の両言語版に書きます。テストを足したり消したりしたら、dev のテストを `--output-junit` を付けて実行し、`python3 tools/readme_counts.py update --build build/dev --junit <ファイル>` を実行してください。sv-tests や母集団を測ったときは、`--svtests` や `--population` も付けます。sv-tests は CI が走る OS ごとに数えるので、`--svtests` には、測った OS を `--os linux` か `--os macos` で添えます。件数が古いと CI が失敗し、nightly の実行も自分の測った値と違えば失敗します。

## 変更の記録

[CHANGELOG.md](CHANGELOG.ja.md) は、kirimasim を使う人のためのものです。使う側から見て何が変わったかを書きます。細部はコミットの履歴にあります。

- Keep a Changelog の区分で書くもの：**Added**（新しく動くようになった構文、システムタスク、オプション）、**Changed**（同じ入力で出力、終了コード、メッセージが変わるもの。仕様書の決まりの変更、ABI の版の変更、目に見える速さやメモリの変化を含む）、**Fixed**（誤っていた結果を直したもの）、**Removed** と **Deprecated**、**Security**（SECURITY.md から届いた報告で直したもの）。
- 書かないもの：テストの追加、CI、内部の作り替え、文書だけの変更、PerfCount の回数の変化。
- 1 項目 1 行で、使う人の言葉で書き、根拠になる仕様書の節を添えます（例：`(VALUE_SEMANTICS.md 3.2)`）。[CHANGELOG.md](CHANGELOG.md) と [CHANGELOG.ja.md](CHANGELOG.ja.md) の全文を同期します。
- 変更と同じコミットで、`[Unreleased]` の下に項目を足します。レビューする人が確かめます。`src/` の変更の多くは内部の変更なので、道具では強制しません。
- 最初のリリース 0.1.0 は、段階 P1 の終わりの 2026-11-15 に出しました。リリースのたびに、`[Unreleased]` を `[<版>] - <日付>` にし、その上に空の `[Unreleased]` を置き、ファイルの末尾の比較のリンクを更新します。版が 0.x のあいだは、Semantic Versioning が認めるとおり、minor の版が上がるときに互換が崩れることがあります。

## コミット

プルリクエストの機能は止めていて、共同作業者は `main` に push し、CI が push された各コミットを確かめます。1 つのコミットには 1 つの目的だけを入れ、コミットのメッセージは英語で、要約の行を 72 文字以内で書いてください。

参加することで、[行動規範](CODE_OF_CONDUCT.ja.md)に従うことに同意したものとします。

## AI の利用と検証資料

AI が作成を支援した変更には [AI 開発方針](AI_POLICY.ja.md)に従って `Assisted-by: <ツール>:<モデルと版>` を付けます。AI を共同著者にせず、既存の期待値の変更は実装と分けてください。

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

報告には規格や仕様の該当箇所と自作の最小例を示してください。
