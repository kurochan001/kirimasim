# CLAUDE.md：kirimasim で作業する Claude Code への決まり

[English](CLAUDE.md) · 英語版が正本で、これはその日本語版です。食い違ったときは英語版に従います。

**改訂（2026-10-24）：** 旧P2→P3・旧P3→P4・旧P4→P5と付け替え、新しいP2（SIR v1）を設けました（tier番号は不変）。[対応表](docs/notes/phase-renumbering.ja.md)。

## プロジェクトの目的

kirimasim は、オープンソースの SystemVerilog シミュレータです。4 値（0・1・X・Z）を既定とし、IEEE 1800-2023 どおりのスケジューリング（タイムスロット内の全イベントリージョンと参照アルゴリズム）を守ったうえで、実用的な速さを目指します。フロントエンドは slang を改変せずに版を固定して使い、中間表現 SIR を経て、インタプリタ（第 1 層）と C++ 生成（第 2 層）が 1 つの実行カーネルを共有して動きます。P1（最初の実行層）は、2026-11-15 に `241e6aaf` で完了と判定しました。`front` が SystemVerilog の広い範囲を SIR に変換し、カーネルがすべてのイベントリージョンを持つスケジューラを持ち、第 1 層が SIR を直接解釈して設計を実行します。P2 は SIR v1 と実行時の境界を確定し、P3 では対象となる RTL の第 2 層 C++ 生成が 0.3.0 で完了しました。P4（2026-12-01 に完了と判定）では、生成コードと VM が待機をまたいで互いを呼び出し、条件を満たす静的アイランドを融合して評価します。状況は README に書いています。

## ライブラリの依存の規則

依存は下の表の向きだけにします。`target_link_libraries` に表に無い依存を足さないこと。

| ライブラリ | 内容 | 依存してよいもの | 状態 |
| --- | --- | --- | --- |
| `front` | slang の呼び出しと、SIR への変換 | slang、`sir` | P1 の範囲の構文を SIR に変換し、ほかは未対応として報告する |
| `sir` | SIR の定義、検証器、テキスト形式 | なし | 定義、型の表、検証器、テキスト形式（`--dump-sir`） |
| `analysis` | X 到達解析、静的アイランド、レベル化、可観測性 | `sir` | 静的アイランドを選び、依存順と帰還の強連結成分を求める |
| `vm` | 第 1 層（バイトコードの生成と実行） | `sir`、`kernel` | SIR を直接解釈する（バイトコードは後で） |
| `codegen` | 第 2 層（C++ の生成とビルド） | `sir`、`analysis` | 対応する RTL の本体を C++20 に変換する |
| `kernel` | 実行カーネル（スケジューラ、値の演算、GC、VPI、DPI-C、波形など） | libfstapi（native FSTの非公開バックエンド）。任意の依存は `solver_adapter` と `fiber_backend` に隔離し、`kernel` はその C++ のインターフェースだけを見る | すべてのイベントリージョンを持つスケジューラ、スロットの格納、4 値のワードの演算、ネットの解決、UDPの表、書式と読み取り、文字列、VCD/FST、型付きコンテナ・objectのヒープAPI、対応範囲のVPI host・net書込み、回数カウンタ、Context |
| `solver_adapter` | 制約ソルバの差し替え口 | `sir`、採用した外部のソルバ | P5 で作る |
| `fiber_backend` | 時間を使う DPI-C の task を止めて再開するファイバー | 採用したライブラリだけ | P5 で作る |
| `valsem` | 値の意味論の参照実装（遅いが明らかに正しい） | なし | 値演算命令、エッジ、駆動強度を考慮したネット値の解決、UDPの表、整数コンテナのセルのモデル |
| `driver` | 実行ファイル `kirimasim` | すべて | コンパイルと実行、`parse`、`--version`、CLI.md の 2 節のうち実装済みのオプション（`--dump-sir`、`--stats=json`、実行の上限など） |

- `kernel` は利用者の設計と一緒にリンクされるので、slang や LLVM に依存させない。
- `kernel` の公開ヘッダ（`src/kernel/include/kirimasim/kernel/`）は C++20 でコンパイルできること。新しいヘッダを足したら `tests/unit/kernel_headers_cxx20.cpp` にも足す。
- 名前空間は `kirimasim::<ライブラリ名>`。

## C++ の版と禁止事項

- 本体は C++23 で、C++26 の機能は使わない。対応するコンパイラ（README の「ビルド」）がすべて C++26 に対応したら C++26 に移る。それまでは、nightly の `cxx26` のジョブが C++26 でビルドとテストをする。
- `kernel` の公開ヘッダと生成コードは C++20。生成コードは例外と RTTI を使わない。
- kirimasim 自身のコード（`src/`、`tests/`）と将来の生成コードは、実数の計算がどの OS と層でも同じビットになるように、`-ffp-contract=off` を付け、`-ffast-math`、`-Ofast`、`-funsafe-math-optimizations` を付けずにビルドする。依存（slang など）には課さない。`CMakeLists.txt` がフラグを付け、`tools/check_release_flags.py` がリリースビルドでこれを検査する。根拠と測定は CODEGEN_SPEC.md の「浮動小数点」（Floating point）にある（2026-10-19 に承認）。
- `src/kernel/` と `src/vm/`（と将来の生成コード）で禁止：`std::shared_ptr`、`dynamic_cast`、`std::function`、`getenv`、`typeid`。`tools/check_banned.py` が検査する。コメントの中のワードも検出されるので、説明文では別の書き方をする。
- `src/` のどこでも、`std::unordered_map` と `std::unordered_set` は、同じ行か直前の行に `// kirimasim: unordered-ok <理由>` を書いたときだけ使ってよい。結果に影響する箇所で走査しない。
- 書き換え可能な大域変数・static 変数・シングルトンを持たない。状態は Context が持つ。ただ 1 つの例外は、driver の SIGINT のハンドラーが立てる旗で、`src/driver/` に置く `volatile std::sig_atomic_t` 1 つだけとする。シグナルのハンドラーは他の何にも届かないためである。driver は Context にその旗へのポインターを渡し、kernel と VM は Context を通してだけそれを読む（2026-10-18 に承認）。
- 実行中に環境変数を読まない。設定は起動時に 1 回だけ読む（`driver` も今は環境変数を読まない）。
- 実行中に信号を文字列名で検索しない（名前の表は VPI・波形・診断のためだけ）。
- 実行カーネルの境界を越えて例外を投げない。エラーは戻り値で返す。
- 演算・エッジ判定・case の一致の意味は `valsem` の参照実装 1 か所で定め、高速版はそれと突き合わせるテストを持つ。

## ビルドとテストのコマンド

```sh
cmake --preset dev && cmake --build --preset dev && ctest --preset dev
cmake --preset release && cmake --build --preset release && ctest --preset release
python3 tools/check_release_flags.py      # release の構成のあとで
cmake --preset asan  && cmake --build --preset asan  && ctest --preset asan
cmake --preset ubsan && cmake --build --preset ubsan && ctest --preset ubsan
python3 tools/check_banned.py
ctest --preset dev -L PerfCount           # 回数の回帰だけ
python3 tools/local_ci.py                 # 上の全部と clang-format・clang-tidy・まだ push していないコミットの check_expected_change をまとめて
```

- push の前に `tools/local_ci.py` を実行し、要約を報告に添える。`main` へは直接 push するので、CI より前に止める関所になる。CI（`ci.yml`）は GitHub の標準のランナー、Linux（x86-64、`ubuntu-24.04`）と macOS（`macos-26`）で動かす。公開のリポジトリなので無料で使える。ワークフローにセルフホストのランナーは使わない。ジョブの公開のログに、動かした機械の名前が出るため。

- テストスイート（`tests/suite/`）は sv-tests 互換のヘッダを持つ。どのテストもまず `kirimasim parse` にかけ、`simulation` のテストは続けて実行して、標準出力、終了コード、標準エラーを比べる（`tools/run_suite_test.py`。TEST_SUITE.md の「今の判定の範囲」）。失敗を期待するテストは `:should_fail_because:` と `:expected_error:`（`<行>:<列>: error: <文>`）を書き、終了コード 2 と、その位置の診断の両方を確かめる。
- PerfCount の期待値は `tests/perf_counts/expected.json`。更新の手順は `tests/perf_counts/README.md`。

## 意味は 1 か所で決め、症状の形ごとに直さない（2026-10-16 に承認）

不具合を症状の形ごとの分岐で直すと、隣の形が壊れたまま残り、分岐どうしの相互作用で直したはずの不具合が戻る。それを防ぐための決まり。

- **意味を決める場所：** 構文の意味は `front`（SIR を作るとき）と `kernel`、値の意味論は `valsem` で決める。`vm` と `codegen` は SIR の命令を機械的に実行・翻訳するだけにし、「この形なら特別に」という判断を置かない。
- **器で意味を変えない：** module の `initial`・`always`、class のメソッド、automatic の task、fork の枝、interface、generate、package のどの中で実行しても、同じ文は同じ SIR になる。違ってよいのは置き場所（スロットかフレームか）だけ。
- **症状の形を条件にしない：** Issue の番号や、特定のテストの形を `if` の条件にしない。不具合を直すコミットには、次の 3 つを書く。
  1. 破っていた規則（規格の節と、`docs/spec/` のどの項か）
  2. その規則を実装している 1 か所（関数の名前）
  3. 同じ規則を通るほかの入口（ほかの構文や器から来ても、その 1 か所を通ることの説明）
- **利用者のソースを文字列として書き換えない：** slang の構文木と意味のモデルの上だけで処理する。
- **ライブラリを特別扱いしない：** UVM などのクラスの名前を C++ 側で見分ける分岐を作らない。uvm-core はそのまま SystemVerilog として実行する。性能のために一部を置き換えるときは、元の SystemVerilog の実行を参照として残し、突き合わせるテストを持つ。
- **隠れたつまみを作らない：** 挙動を切り替えるのは、CLI.md に載せたオプションだけにする。
- **シミュレータにテストスイートの知識を入れない：** 本体は合否の文字列（PASS・FAIL）を出さない。ファイルの名前やパスで挙動を変えない。テストのメタデータ（`:should_fail_because:` など）を読まない。合否は `tools/` の判定の道具だけが決める。`tools/check_banned.py` で検査する。
- **違法な入力は既定で拒否する：** slang の診断を緩めない。互換のために緩めるときは、既定は厳格のままにし、緩めるオプションとその一覧を CLI.md に載せる。
- **不具合のテストは機能別テストマトリクスで足す：** 再現例 1 本ではなく、その機能別テストマトリクス（置き場所 × 読み書きの仕方 × 名前の綴り × 器）のテストを、ジェネレータで作って足す（TEST_SUITE.md）。テストの名前は規格の節と機構で決め、Issue の番号にしない（番号はヘッダの `:issue:` に書く）。
- **機構ごとにまとめて直す：** 同じ機構（同じ節）の不具合が 3 件たまったら、1 件ずつ直すのをやめ、その機能別テストマトリクスを作ってから直す。
- **Issue を閉じる条件：** 本文が挙げた症状の数と、テストの検査点の数が一致し、隣の形を行列で確かめた結果を閉じるときのコメントに書いたときだけ閉じる。「残りは後で」と書いて閉じない（残すなら別の Issue にする）。

## コミットの書き方

- 1 つの目的ごとに 1 コミット。メッセージは英語で、1 行目は 72 文字以内。
- AI が手伝ったら、トレーラーに `Assisted-by: Claude Code:<モデル名と版>` を付ける。`Co-Authored-By` は付けない。
- `Signed-off-by` は付けない。DCO の運用はしていない。
- 人が仕様やその変更を承認したことを記録するコミットには、`Approved-by: <名前> <noreply のアドレス>` を付ける。push の前に人が読んだコミットには、同じ形で `Reviewed-by:` を付ける（AI_POLICY.md の「人の貢献の記録」）。`docs/spec/` のファイルか既存の期待値を変えるコミットに `Approved-by` があることは、`tools/check_expected_change.py --require-approval` が、`tools/local_ci.py` と、CI の push された各コミットで確かめる（2026-11-12 に追加）。
- コミットの作者のメールアドレスは GitHub の noreply アドレスにする。

## 期待値を変える変更は別の PR にする

既存の期待値（`tests/perf_counts/expected.json` の既存の項目、`tests/**/expected*`、`tests/**/*.expected`、`tests/**/*.stderr`、`tests/**/*.choice`、`tests/**/*.warnings`、`tests/**/*.stdout`、`tests/**/*.accepted`、`tests/gates/*.txt` の既存の行、`:expected_stdout:` の行、`tests/suite/` の既存のテストの本体）を変える・消す・緩める変更と、既存のテストファイルの削除・名前の変更は、`src/` の変更と同じ PR に入れない。`tests/unit/` のユニットテストは、関数名の変更などに合わせて実装と同じ PR で直してよいが、`EXPECT_*` と `ASSERT_*` を弱めてはいけない（CI が変わったアサーションを警告に出し、人がレビューで見る）。理由と規格の節番号を書いた別の PR にする。新しいテストと新しい期待値の追加は、実装と同じ PR でよい。テストを通すために期待値やテストを書き換えてはいけない。食い違ったら、まず実装と期待値のどちらが規格どおりかを人に示す。`tools/check_expected_change.py` が CI で検査する。

## 公開リポジトリに入れてはいけないもの

- 非公開の設計資料（設計仕様書の原本、図、報告）。リポジトリの文書は、それを要約して書き直したものにする。
- 非公開の前身プロジェクトの名前、コード、内部の情報。
- IEEE 1800 の本文、図、例のコードの引き写し（節番号を示し、自分の言葉で要約するのはよい）。
- ホームディレクトリの絶対パス、ユーザー名、メールアドレス（GitHub の noreply、`CODE_OF_CONDUCT.md` の連絡先、`THIRD_PARTY_NOTICES.md` がそのまま写す第三者のライセンスの著作権表示にあるものを除く）、機械の識別子。
- 勤務先や業務に関する情報。
- 商用シミュレータの出力（そもそも実行・比較・リバースエンジニアリングをしない。`docs/spec/AI_POLICY.ja.md` の「クリーンルーム」と `docs/FAQ.ja.md` を参照）。

## GPL と LGPL のコード、考え方の出典（2026-10-21 に承認）

- Icarus Verilog と Verilator のソースコード（クリーンルーム）も、そのほかの GPL や LGPL（版を問わない）のソースコードも読まない。移植もしない。ツールの動作は、規格と、実行した結果から知る。slang は MIT ライセンスの依存なので読んでよい。
- よそから取り入れてよいのは考え方だけで、出典は、論文、公式ドキュメント、Issue の議論、人が書いた設計メモ（コードを含まないもの）に限る。それらに引かれたコードは取り入れない。
- そうした出典の考え方を使ったときは、設計メモに出所を書く。考え方を使う `docs/spec/` の節が出典を挙げ（SYSTEM_TASKS.md の 13 節が SplitMix64 の発表を挙げているように）、長くなるメモは `docs/notes/` に `<題>.md` と `<題>.ja.md` として置く。
- テストも同じ扱いにする。他のプロジェクトの Issue の再現コードやテストスイートを写さず、バグの内容から書き直す。

## 分からないことは「未確認」と書く

版の番号、ライセンス、規格の解釈、ツールの動作など、確かめていないことを推測で埋めない。文書と報告には「未確認」と書き、確かめる方法を添える。版の番号は実際に調べた値を使う。

## 仕様と食い違う変更

`docs/spec/` の詳細仕様書と食い違う変更が必要になったら、実装する前に、仕様書の修正案として人に提案し、承認を受けてから実装する。正式な文面が決まっている文書（ライセンス、行動規範など）は記憶から書かず、公式の配布元から取得する。新しい依存を足すときと、新しいツールをインストールする必要があるときは、止まって人に確かめる。
