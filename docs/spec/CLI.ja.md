# CLI：コマンドライン

[English](CLI.md) · 英語版が正本で、これはその日本語版です。食い違ったときは英語版に従います。

**読み方：** この契約には実装段階の異なるインターフェースが含まれるため、現在のdriverで使えるオプションは[リファレンスマニュアル](../REFERENCE_MANUAL.ja.md#コマンドラインオプション)で確認してください。


**FST 改定（2026-11-03 承認）：** [FST 契約1〜8節](../notes/fst-p1-proposal.ja.md)で2.2の `.fst` の意味を定めます。native backend と、別途の CLI 期待値移行を含みます。native 出力と別途承認済みの既存1件の移行には、[実行の証拠](../notes/fst-execution.ja.md)があります。

**改訂（2026-10-24）：** 旧P2→P3・旧P3→P4・旧P4→P5と付け替え、新しいP2（SIR v1）を設けました（tier番号は不変）。[対応表](../notes/phase-renumbering.ja.md)。

**改訂（2026-11-29）：** `--fail-on-error`（2.2 節）、`--result`（2.3 節）、結果ファイル（2.8 節）を足し、5 節のコード 1 の行にオプションの名前を書き、6 節からその名前の項目を除きました（承認済み）。[P10 M1 の提案書](../notes/p10-m1-proposal.ja.md)。

**改訂 (2026-11-26)：** P3〜P7 ロードマップ改訂により、旧 P4→P5・旧 P5→P6 と付け替えました。[ロードマップ改訂](../notes/p3-p7-roadmap-revision.ja.md)。

優先度：P1。状態：**承認済み（2026-10-15）**。2026-10-16 に、`--max-time` の書き方と打ち切り方（2.5 節）と、終了の理由の行の時刻の書き方（4 節）を足した（承認済み）。同日、時刻が進まない実行の上限の既定値（2.6 節）と、slang の言語の版（2.1 節）を足した（承認済み）。2026-10-18 に、コード 2 に設計が起こす実行時の誤りを含めた（5 節。承認済み）。同日、4 節の版の行の例を、シードの無い今の形にした（承認済み）。2026-10-19 に、2.6 節の上限に `--max-slot-events` を足した（承認済み）。同日、リソース上限（2.2 節、2.7 節）と終了コード 6（5 節）を足した（承認済み）。同日、実時間の上限を 2.2 節、2.7 節、5 節に足した（承認済み）。同日、`--stop` を 2.2 節と 5 節に足した（承認済み）。同日、P2 以降のオプションに `--race-nba` を足した（2.3 節。承認済み）。同日、`--init-values`、`--cond-x`、`--bounds-check` を 2.2 節に、`--init-values` が書く行を 4 節に足した（承認済み）。同日、`--autoflush` を 2.2 節に足した（承認済み）。同日、`--mintypmax`、`--report-pulses`、`--wave-glitches` を 2.2 節に足した（承認済み）。同日、P2 以降のオプションに `--randomize-fail` と `--assert-incomplete` を足した（2.3 節。承認済み）。同日、上限の報告の最後のプロセスと直前のイベント（2.6 節）と、診断の名前の付け方（6 節）を足した（承認済み）。同日、6 節から UNSPECIFIED_BEHAVIOR.md の 7.3 節の名前の一覧を指した（承認済み）。同日、slang のエラボレーションの上限を 2.1 節に足した（承認済み）。同日、ソースの中の config から取るトップを 2.1 節に足した（承認済み）。2026-10-21 に、`--seed` を SYSTEM_TASKS.md の 13 節で決め、版の行にシードを足した（2.2 節、4 節。承認済み）。同日、スタックが尽きる前に止まることを 2.7 節に足した（承認済み）。設計仕様書の「外部インターフェース」の案を、実装する段階ごとに整理し、決まっていなかった点（出力の行き先、`--dump-sir`、プラス引数）を足した。

この文書は、kirimasim のコマンドラインの形、オプション、終了コード、kirimasim 自身が出すメッセージの形を定める。終了の理由とコードの意味は SCHEDULER_SPEC.md の 16 節、システムタスクの出力は SYSTEM_TASKS.md に従う。

## 1. コマンドの形

```text
kirimasim [オプション] <ファイル>... [+プラスアーグ]...     コンパイルして実行する（既定）
kirimasim parse [オプション] <ファイル>...                  構文の解析とエラボレーションだけを行う
kirimasim --version | --help
```

- サブコマンドを書かないときは、コンパイルして実行する。
- `parse` は、P0 からある形のまま残す（テストスイートの P0 の確認に使う）。
- コンパイル済みのモデルを使い回す `build` と `run <モデル>` は P3、DPI ライブラリを作る `lib-create` は P6 で足す（設計仕様書の「外部インターフェース」）。

## 2. オプション

「段」は、P1 の中で実装する順（M3a、M4、M7 など）。その段より前には受け付けない（知らないオプションとして誤りにする）。

### 2.1 入力（slang にそのまま渡す）

- **共通の入力形式（2026-10-29に承認）：** 人が[共通入力オプションの修正案](../notes/cli-common-input-options-proposal.ja.md)を承認しました。
  既存のプラス形式に`-I`・`-D`を追加し、記載済みのライブラリ探索に連結形の`-y`を追加します。
  以下の規則を通常実行と`parse`の両方に適用します。
- **言語の版（2026-10-16 に承認）：** kirimasim は、slang を常に IEEE 1800-2023 の版（slang の `--std=1800-2023`）で動かす。slang の既定は 1800-2017 で、その版では、大きさの指定の無い 32 ビットを超える 10 進のリテラルを 32 ビットに切り詰めるなど、規格の 2023 年版と違う扱いがある（5.7.1。slang v12.0 で確かめた）。版を選ぶオプションは置かない（CLAUDE.md の「隠れたつまみを作らない」）。

| オプション | 意味 | 段 |
| --- | --- | --- |
| `-f <file>` | ファイルの一覧を読む | M3a |
| `+incdir+<dir>`、`+define+<名前>[=<値>]` | インクルードの場所と、マクロの定義 | M3a |
| `-I<dir>`、`-I <dir>` | インクルードパスを追加する。`+incdir+`と混在した指定順も保つ | M3a |
| `-D<名前>[=<値>]`、`-D <名前>[=<値>]` | マクロを定義する。値の省略は`1`、明示した空の値は空のまま | M3a |
| `--top=<名前>` | トップのモジュール、または config（モジュールと同じ名前の config は `<名前>:config` で指す）。複数書ける。ほかの config が使う config（`use <セル>:config`、33.4.2）は、使う側の下の設計の一部だけを構成する。ソースのそれ以外の config を、トップの config とする（2026-11-14 に改訂、承認済み）。`--top=<モジュール>` は、design 文でそのモジュールを名指すトップの config がちょうど 1 つあれば、その config を使う。ソースに config を入れることが、その config の指定になるため（33.5.4）。2 つ以上が名指すときは、2 つ目の位置のエラーで `--top=<config>:config` を求める。どれも名指さなければ、そのモジュールだけを使う（2026-11-14 に改訂、承認済み）。書かないとき：ソースにトップの config が 1 つあれば、その config（design 文がトップのセルを名指す。33.5.4。2026-10-19 に追加、承認済み）。2 つ以上あれば、2 つ目の位置のエラーで `--top` を求める。どちらでもなければ slang が選ぶ（どこからも参照されないモジュール）。ライブラリとして読むファイルの config は数えない。`--top <名前>` と 2 つの引数に分けて書いても同じ（2026-11-11 に追加、承認済み：driver、説明書、テストにはすでにあった） | M3a |
| `-y<dir>`、`-y <dir>`、`+libext+<ext>`、`--libdir=<dir>` | ライブラリの検索 | M7 |
| `--vpi=<file>` | 共有ライブラリのパスを明示。[承認済みVPI契約](../notes/vpi-p1-proposal.ja.md)に従い、繰返し可能で指定順に読む | M7 |
| `-W<名前>` | slang の警告 | M7 |
| `--compat=default\|vcs\|all` | 固定版slangの互換プロファイル。以下を参照 | M7 |
| `--max-hierarchy-depth=<n>`、`--max-generate-steps=<n>`、`--max-constexpr-depth=<n>`、`--max-constexpr-steps=<n>` | slang のエラボレーションの上限：インスタンスの階層の深さ、generate ブロックの手順の数、定数の評価の深さと手順の数。既定は slang の既定（UNSPECIFIED_BEHAVIOR.md の 6.1 節の A11、A12。2026-10-19 に承認） | M7 |
| `--error-limit=<n>` | slang が "too many errors" で止まるまでに報告するエラーの数。そのメッセージが案内するオプション。既定は slang の既定の 20、0 は上限なし。数は slang が読み、0 以上の整数でないものは拒否する（終了コード 2）（2026-11-13 追加、承認済み） | M3a |
| `--single-unit` | コマンドラインのすべてのファイルが、与えた順に 1 つのコンパイル単位を作る（3.12.1）。あるファイルの、どの設計要素の外にもある宣言とマクロが、その後ろのファイルから見える。指定しないときは、ファイルごとに別のコンパイル単位（slang の既定）。標準がどちらを既定としているかは未確認（2026-11-13 追加、承認済み） | M3a |
| `--timescale=<単位>/<精度>` | timescale の指定が無いファイルの既定（SCHEDULER_SPEC.md の 1 節） | M4 |

kirimasim の既定では、標準が認めるコードを拒む slang のエラーのうち 4 つを警告にする：`index-oob`（7.4.5）、
`range-oob`（11.5.1。2026-11-12 に追加、承認済み）、`string-int-concat`（11.4.12.2）、`string-in-constraint`（18.3）。
`-Werror=<名前>` で、それぞれをエラーに戻せる（2026-11-07 に承認）。

既存の互換モードの転送を、固定版slangのプロファイルで実装します。省略/`default`は厳格な既定、
`vcs`・`all`はその版のcompilation/analysisフラグと診断の基準値を選びます。
[現行pinの一覧](../measurements/2026-11-28/compatibility-8970e0b1-profiles.json)には、
`vcs`・`all`の動的配列writer緩和も含みます。実行用driverの再解析では、既存の
ソースwriter制約を保つため、この緩和も解除します。
[モードの詳細](../notes/compatibility-execution.ja.md)に緩和を列挙します。`vcs`のincludeパス優先と、
最初以外のmacro継続行の末尾空白の扱いは、`all`では既定で有効にしません。
同一モード指定の繰返しは、固定版enum parserの最後の指定を保ちます。空・未知の名前は入力エラーです。
言語の版は変えません。フロントエンドの受理で実行可能なSIRの制約は外れず、緩い診断で隠れた
ソースのwriter競合は位置付きのコンパイルエラー（2）、実際のSIR検証器の不具合は内部エラー（3）です。
1800-2023 の 18.3 に従い、乱数変数を含まない文字列の部分式にはこの警告が出ない。乱数変数を引数に取る文字列関数の呼び出しには、上記の警告設定が適用される。

`-I`は既存のローカルinclude探索規則を維持し、モジュールライブラリの探索先は追加しません。
`-y`・`--libdir`はslangのライブラリ解決と既存の`+libext+`規則を使い、インクルードパスは
追加しません。ディレクトリを繰り返した場合も、ユーザーの指定順を保ちます。

`-D`の値は、`+`や2個目以降の`=`も含めてそのまま渡し、区切り文字の異なる`+define+`形式へ
置換しません。空白を含む有効なディレクトリ引数を保ちます。ディレクトリ引数の不足・空文字列、
空のマクロ名は入力エラー（終了コード2）です。コンパイル時のマクロと実行時のプラス引数は
区別します。`-f`の相対パスは作業ディレクトリが基準です。これらの形式はCLI全体の完全互換を
意味しません。実測したシミュレータでも値なしの`-DNAME`の既定値は異なるため、移植する
コマンドでは`-DNAME=1`など、値を明記します。

### 2.2 実行

| オプション | 意味 | 段 |
| --- | --- | --- |
| `--max-time=<時刻>` | この時刻に達したら打ち切る（理由 time_limit、コード 4）。時刻は単位付き（例 `10us`）。書き方と打ち切り方は 2.5 | M4 |
| `--max-time-ok` | time_limit をコード 0 として扱う | M4 |
| `--max-scc-iter=<n>`、`--max-zero-delay=<n>`、`--max-slot-events=<n>`、`--max-steps=<n>` | 時刻が進まない実行の上限（理由 zero_time_limit、コード 5）。意味と既定の値は 2.6 | M4 |
| `--max-procs=<n>`、`--max-call-depth=<n>` | リソース上限（理由 resource_limit、コード 6）。意味と既定の値は 2.7（2026-10-19 に承認） | M7 |
| `--max-wall-time=<秒>` | 実時間の上限（理由 wall_time_limit、コード 4）。2.7（2026-10-19 に承認） | M7 |
| `--stop=finish\|ignore\|error` | `$stop` で何をするか：終わる（既定）、続ける、コード 1 で終わる（SCHEDULER_SPEC.md の 16.2 節。2026-10-19 に承認） | M7 |
| `--init-values=x\|zero\|one\|random` | 初期値の無い 4 値の変数とメモリの初期値：x（既定。規格のとおり）、0、1、`--seed` から決める乱数のビット（VALUE_SEMANTICS.md の 1.4 節。2026-10-19 に承認） | M7。`random` は `--seed` の後 |
| `--cond-x=off\|warn\|error` | `if` と `?:` の条件、`case` の式が x か z のビットを含んだことを知らせる。`warn` は箇所ごとに 1 回出し、終わりに回数を出す。`error` は最初の 1 回で、設計が起こす実行時の誤りとして終わる（VALUE_SEMANTICS.md の 3.9 節、4.1 節、4.2 節。2026-10-19 に承認）。既定は `off` | M7 |
| `--bounds-check=off\|warn` | 実行時の範囲の外の添字と位置を、箇所ごとに 1 回知らせる（VALUE_SEMANTICS.md の 3.11 節。2026-10-19 に承認）。既定は `off` | M7 |
| `--autoflush` | 表示のタスクのたびに標準出力を書き出す（SYSTEM_TASKS.md の 2 節。2026-10-19 に承認）。既定は無効 | M7 |
| `--seed=<n>` | `$urandom`、`$urandom_range`、`randcase` の既定のシード：2^64 未満の整数で、既定は 0（SYSTEM_TASKS.md の 13 節。2026-10-21 に追加、承認済み） | M7 |
| `--wave=<file>.fst\|.vcd`、`--wave-scope=<パターン>` | 波形の出力と範囲（WAVEFORM.md の 5 節。native VCD/FST、ベース名は空でないこと） | M7 |
| `--wave-glitches` | タイムスロットの終わりの値だけでなく、その中のすべての変化を波形に記録する（2026-10-19 に承認） | M7。`--wave` と同じ |
| `--mintypmax=min\|typ\|max` | `min:typ:max` の遅延のどれを使うか。既定は `typ`（SCHEDULER_SPEC.md の 12 節。2026-10-19 に承認） | M7 |
| `--report-pulses` | 慣性の遅延が消したパルスを情報として知らせる（SCHEDULER_SPEC.md の 12 節。2026-10-19 に承認）。既定は無効 | M7 |
| `--fail-on-error` | `$error` が 1 回以上報告された実行は、コード 0 で終わるはずだったときにコード 1 で終わる。実行を途中で打ち切らず、`final` は動き、終了の理由は変わらない。else のない `assert`・`assume` の失敗は、`$error` を呼ぶので数える（SYSTEM_TASKS.md の 10.1 節）。unique・unique0・priority の違反の報告は数えない（SYSTEM_TASKS.md の 10.4 節）。既定は無効 | P10 |

実装状況（2026-10-23）：第 1 層は、packed 値の選択と固定長の unpacked 配列の
アクセスに `--bounds-check=off|warn` を使える。automatic/ref の格納先と NBA も
含む。最後の集計では不正な読み書きの回数とソース位置の数を出す。
[VALUE_SEMANTICS.md の 3.11 節](VALUE_SEMANTICS.ja.md)と
[使い方](../P1_FEATURES.ja.md)を参照。

`--autoflush`・`--stop=finish|ignore|error`・`--max-wall-time` も第 1 層で実装済み。
標準出力のフラッシュは Context の Output、停止方針と実時間の検査は Scheduler が
持つ。実時間は、静的初期化を含む SIGINT の検査点で調べ、final は中断しない。
[使用例](../P1_FEATURES.ja.md)と、CLI の
[実行中の出力](../../tests/cli/run_autoflush_tests.py)・
[停止方針](../../tests/cli/run_stop_tests.py)・
[実時間の上限](../../tests/cli/run_wall_time_tests.py)のテストを参照。

### 2.3 出力と開発用

| オプション | 意味 | 段 |
| --- | --- | --- |
| `--dump-sir` | SIR を作り、検証器を通したあと、テキスト形式（SIR_SPEC.md の 9 節）で標準出力に書いて終わる。実行はしない。検証器が誤りを見つけたら、標準エラーに書いてコード 3 で終わる | M3a |
| `--stats=json` | 回数カウンタを、終わったときに JSON で標準出力の最後に書く（PERFORMANCE.md）。テストスイートの標準出力の比較では使わない | M3a |
| `--log=<file>` | 標準出力の写しをファイルにも書く | M7 |
| `--diag-format=json` | エラーと警告を、ID と規格の節番号付きの JSON で標準エラーに書く | M7 |
| `--enable-pass=<pass>`、`--disable-pass=<pass>` | 最適化のパスを入れる、または切る。何度でも書ける。今あるパスは `islands`（CODEGEN_SPEC.md の静的アイランド）だけ。段階 3 の承認（2026-11-23）以降、通常実行では既定で島を作る。明示指定は最後のものを使う。知らないパスはコマンドラインの誤り（コード 2）（2026-11-14 に承認） | P3 |
| `--report-islands=<file>` | 解析の後、プロセスごとに 1 行で、入った島か、外した理由コード（CODEGEN_SPEC.md の「静的アイランド」）をファイルに書き、最後に島の数、メンバーの数、理由コードごとの件数を書く。実行は変えない（2026-11-14 に承認） | P3 |
| `--report-tier=<file>` | シミュレーション終了後、SIR のプロセス順に JSON Lines を 1 行ずつ書く。ID・名前、島または静的な除外理由、通常の本体を生成しようとして最初に失敗した理由、同じ島の生成を妨げたメンバーの ID を示す。待機する本体を一部だけ生成した場合は、VM に残した入口点ごとに最初のブロックと理由を、ブロック順に `vm_segments` に示す。それ以外は空とする（CODEGEN_SPEC の入口点）。生成した本体の実呼び出し、VM によるプロセス実行とその SIR 命令数を数える。`--tier-check` の照合に使った VM 実行と生成本体の呼び出しは別に数える。静的初期化と通常プロセスを含む各再開が対象。独立したガードや監視コールバックの命令はプロセス別集計から除く。VM 専用の実行では生成を未試行と記録する。単一シミュレーションで明示的に指定でき、構文解析・SIR 出力・競合探索とは併用できない。 | P3 |
| `--report-fusion=<file>` | 各候補領域の実際の融合・従来経路の選択を、版付き JSON として実行後に書く。単一シミュレーションで明示的に指定し、構文解析・SIR 出力・競合探索とは併用できない。 | P4 |
| `--result=<file>` | 実行が終わったときに、実行についての JSON ファイルを 1 つ書く。スキーマは `kirimasim.result/1`（2.8 節）。シミュレーションが始まる前に実行が終わったときも、上限で終わったときも書く。設計の出力と波形は変えない。書けたときは、終了コードも変えない | P10 |
| `--tier=vm\|auto\|native` | VM、生成した島の自動利用、ネイティブビルドの明示指定を選ぶ。自動モードはコンパイラを利用できないとき VM で実行する。ネイティブを明示した場合、コンパイル・ロードの失敗は終了コード 2 とする。どちらのモードも生成未対応の島は VM で実行する。 | P3 |
| `--cxx=<実行ファイル>`、`--cache-dir=<ディレクトリ>` | コンパイラの実行ファイル（既定は `c++`）と生成モジュールの保存先を選ぶ。既定の保存先は `$XDG_CACHE_HOME/kirimasim` または `$HOME/.cache/kirimasim`。 | P3 |
| `--tier-check` | 第 2 層で、島の評価を 1 回ごとに第 1 層の島実行と比べる。比べるのは、書いたスロットとその値、積んだ NBA。食い違ったら、島、メンバー、時刻、スロットを標準エラーに 1 行で報告し、kirimasim 自身の誤りとしてコード 3 で終わる（2026-11-14 に承認） | P3 |

`--report-fusion` の第 1 版は最上位に `schema` と `regions` を持つ。
各候補を決定的な領域 ID 順に並べ、融合呼び出し `fused_calls`、
区間内の論理メンバー評価 `fused_member_evals`、直接書き込み
`direct_writes`、観測による従来経路の回数 `observer_fallbacks`、
発行時に登録した NBA 区間 `nba_runs`、`heap_pushes`、`heap_pops`、
従来経路を選んだ理由別の回数を記録する。VM 専用では生成版の呼び出しは 0。
`--report-tier` は実際に呼んだ個別の生成本体を数え、融合関数に
インライン化された評価は `fused_member_evals` で確認する。
既存の `--stats=json` と PerfCount は論理件数を維持する。

`--dump-sir=0` は `--dump-sir` と同じ診断用形式を選ぶ。
`--dump-sir=1` は検証済みの形式 1 の設計を標準出力に書く。
`--load-sir=<file>` は保存した設計を一つ読み、選択した実行層で実行する（既定は VM）。
ダンプ指定を併用すると、保存した設計の表示や正準化ができる。
入力ファイルの上限は 64 MiB。読み取り失敗、構文違反、未対応の版、検証違反は
シミュレーションの開始前に終了コード 2 を返す。`--load-sir` にはソースファイル、
エラボレーション用オプション、`parse` コマンドを併用できない。
形式 1 のダンプと `--stats=json` の併用は入力エラーになる。
実行オプションとプラス引数は読み戻した設計に適用する。条件の X 診断、
標準と異なる初期値、VPI を読み戻し時に使うには、ダンプを作るときにも
対応する機能を有効にする。設計には生成時に有効だった三つの機能を記録する。

両方の実行層で `--state=4`（既定）と、明示的な近似 `--state=2` を受理する。`--report-state-opt` は記憶域の判定と島ごとの評価回数を報告する。競合の探索には `--race-check=<n>`、`--race-seed=<n>`、`--race-nba` を使う（SCHEDULER_SPEC.md の 11 節）。`--public=<パターン>` と `--preserve=none|ports|all` で保持する名前やスロットを選ぶ。`--preserve=ports` はソースのコンパイル時に指定すると保存済みの設計に印が残る。

失敗した乱数化を扱う `--randomize-fail=warn|error` と、終了時に未完了のアサーション試行を扱う `--assert-incomplete=ignore|warn|fail` は P5 で追加する（2026-10-19 承認）。`--randomize-fail=error` では、失敗した `randomize()` は、`--cond-x=error` と同じく、設計の実行時のエラーとして実行を終える（終了コード 2）。既定の `warn` では警告 `kirima-randomize-failed` を出して 0 を返す（2026-12-03 承認。RANDOMIZE_SPEC.md）。

### 2.4 プラス引数

- `+` で始まる引数のうち、`+incdir+`、`+define+`、`+libext+` でないものは、実行時のプラス引数とする。書かれた順のまま、`$test$plusargs` と `$value$plusargs` に渡す（SYSTEM_TASKS.md の 9 節）。
- プラス引数はファイルの名前として扱わない。

### 2.5 `--max-time` の書き方と打ち切り方（2026-10-16 に承認）

- 書き方：0 以上の 10 進の数（小数を含んでよい）と、単位 `s`、`ms`、`us`、`ns`、`ps`、`fs` のどれか。間に空白を入れない（例：`10us`、`1.5ns`）。それ以外はコード 2 の誤りにする。
- 値は、設計全体の精度（SCHEDULER_SPEC.md の 1 節）の刻みに換算する。刻みに割り切れなければ、遅延と同じく、最も近い刻みに丸め、ちょうど半分なら 0 から遠い方へ丸める（SCHEDULER_SPEC.md の 1 節。64 ビットに収まらなければコード 2）。
- 打ち切り方：その時刻**以下**のイベントはすべて実行する。その時刻より後のイベントが次に来るとき、時刻を `--max-time` の値にして、理由 time_limit で終わる。`final` は実行する（SCHEDULER_SPEC.md の 16.2 節）。

### 2.6 時刻が進まない実行の上限（2026-10-16 に承認）

| オプション | 数えるもの | 既定の値 |
| --- | --- | --- |
| `--max-zero-delay=<n>` | 1 つのタイムスロットの中で、イベントを Active か Reactiveリージョンへ移した回数（SCHEDULER_SPEC.md の 3 節の「移す」の回数。`#0` の再開、NBA の反映の後の評価などで増える） | 1000000 |
| `--max-slot-events=<n>` | 1 つのタイムスロットの中で、どの領域かを問わず実行したイベントの数（`--stats=json` が `sched.events.*` として数えるイベント）。再開、反映、評価のたびに増え、1 つの領域の中でプロセスが起こし合うときにも増える。これは `--max-zero-delay` では数えない（2026-10-19 に追加。承認済み） | 100000000 |
| `--max-steps=<n>` | 1 つのプロセスが、待たずに続けて実行した第 1 層の命令の数（`forever begin end` のように、待ちの無いループで増える） | 1000000000 |
| `--max-scc-iter=<n>` | 静的アイランドの中の強連結成分の繰り返し。第 1 層の島実行と第 2 層の両方（P3。層は 2026-11-14 に承認） | 65536 |

- `0` は「上限なし」を表す。
- 2 メンバーが 4096 ビットを 1 ビットずつシフトする帰還回路は、4097 回で収束した。既定の上限はこの実測回数の 15 倍以上である。成分内で同じメンバーか、それより前のメンバーに評価が戻ると次の反復が始まる。
- 既定の値の根拠（2026-10-16 に測った）：
  - release の構成の第 1 層は、待ちの無いループで毎秒およそ 3.5 億命令を実行した。dev の構成もほぼ同じで、asan の構成ではおよそ半分の速さだった。`--max-steps` の既定で止まるまでの時間は、release でおよそ 3 秒、asan でおよそ 6 秒になる。
  - `#0` の再開は、100 万回でおよそ 0.04 秒だった。
  - `--max-steps` を大きめにしたのは、`initial` の中で大きなメモリを 1 つのループで初期化する設計（1600 万ワードなら、およそ 1 億命令）を誤って止めないためである。
  - `--max-slot-events`（2026-10-19 に測った）：起こし合う 2 つのプロセスが既定の値に達するまでの時間は、release でおよそ 7 秒、dev で 8 秒、ubsan で 14 秒、asan で 32 秒だった。既定の値は、イベントが 100 万あるタイムスロット（1 つのクロックエッジで 100 万のプロセスが起きる設計など）に対して 100 倍の余裕を取る。
- この既定の値は、M6 で sv-tests と実設計を実行したときに見直す。変えるときは本書を直し、人の承認を受ける。
- 上限に達したら、終了の理由の行（4 節）の前に、どの上限に達したかを 1 行で標準エラーに書く。形：
  - `kirimasim: error: time did not advance: <n> moves into the Active region in one time slot (--max-zero-delay=<n>)`（reactive の組なら `Reactive`）
  - `kirimasim: error: time did not advance: <n> events ran in one time slot (--max-slot-events=<n>)`
  - `kirimasim: error: time did not advance: process "<プロセスの名前>" ran <n> instructions without waiting (--max-steps=<n>)`
  - プロセスの名前は SIR のプロセスの名前（`top.initial0` など）。
- **最後のプロセスと直前のイベント（2026-10-19 に承認）：** 形を変えない 1 行目の後に、そのタイムスロットに最後にイベントを積んだプロセスと、そのタイムスロットの直前のイベントを新しい順に最大 32 件、それぞれの領域、プロセス、ソースの位置、何をするかとともに出す。例：

  ```text
  kirimasim: error: time did not advance: 1000000 moves into the Active region in one time slot (--max-zero-delay=1000000)
    last process: top.u_ctl.always0 (always at ctl.sv:12)
    last events (newest first):
      Inactive  top.u_ctl.always0  ctl.sv:15  resume after #0
      Active    top.u_ctl.always0  ctl.sv:14  blocking assignment
  ```

  足した行は字下げし、`: error: ` を含まないので、`:expected_stderr:`（TEST_SUITE.md）は比べない。

### 2.7 資源と実時間の上限（2026-10-19 に承認）

| オプション | 数えるもの | 既定の値 |
| --- | --- | --- |
| `--max-procs=<n>` | 実行時に作られ（`fork` の子など）、まだ終わっていないプロセス。エラボレーションが作る静的なプロセス（連続代入、ゲート、`always`、`initial` など）は数えない。その数は実行の前に決まり、大きなゲートレベルの設計が既定の値で止まってはならないため | 1000000 |
| `--max-call-depth=<n>` | 1 つのプロセスが同時に入れ子にしている呼び出し。待つ task の呼び出しとそれ以外を合わせて数える（SCHEDULER_SPEC.md の 16.2 節） | 10000 |
| `--max-wall-time=<秒>` | シミュレーションを始めてからの実際の経過秒数（コンパイルは数えない）。整数。理由は wall_time_limit で、コードは time_limit と同じ 4（どちらも実行を打ち切るため） | 無し |

- `--max-procs=0` と `--max-wall-time=0` は、2.6 と同じく「上限なし」を表す。`--max-call-depth=0` は受け付けない（コード 2）。シミュレーションのスレッドのスタックの大きさをこれで決めるため（RUNTIME_ABI.md の 5 節）。
- `--max-procs` はプロセスを作る時点で、`--max-call-depth` は呼び出す時点で、`--max-wall-time` は SIGINT の確認点で確かめる（SCHEDULER_SPEC.md の 16.2 節）。`--max-time-ok` は wall_time_limit には効かない。
- 既定の値の根拠：`--max-call-depth` は、今のスタックで測った深さのまま（RUNTIME_ABI.md の 5 節）。`--max-procs` は 2026-11-13 に測った（release ビルド、macOS arm64、1 つのプロセスが `fork ... join_none` で子を作る形）。生きている子 1 つあたり約 1 KB なので、既定の値は、終わりなく fork する実行を約 1.0〜1.2 GB、2 秒以内で止める。既定の値はこのままとし、2.6 のとおり、実設計を実行したときに見直す。`--max-call-depth` がいくつでも、実行はスレッドのスタックが尽きる前にも止まる（RUNTIME_ABI.md の 5 節。2026-10-21 に追加、承認済み）。
- 段：M7。P1 の計画はこれらのオプションの段を決めておらず、残っている段は M7 だけである。
- 上限に達したら、終了の理由の行（4 節）の前に、どの上限に達したかを 1 行で標準エラーに書く。形：
  - `kirimasim: error: resource limit reached: <n> live processes made at run time (--max-procs=<n>)`
  - `kirimasim: error: wall-clock limit reached: <n> seconds (--max-wall-time=<n>)`
  - `kirimasim: error: the memory for the run ran out`（2026-11-12 に追加、承認済み）：実行中かコンパイル中に、メモリを確保できなかった。どのオプションの上限でもない。理由は resource_limit、コード 6。コンパイル中も同じコードで、その場合は終了の理由の行は続かない。
  - 呼び出しの深さは、設計が起こす実行時の誤りの形のまま、文の位置とインスタンスの階層名を含める（SCHEDULER_SPEC.md の 16.2 節）：`<file>:<line>: error: calls nested more than <n> deep (--max-call-depth=<n>) [<階層名> @ <時刻>]`。

### 2.8 結果ファイル（2026-11-29 に承認）

`--result=<file>`（2.3 節）は、実行についての JSON ファイルを 1 つ書く。スキーマは `kirimasim.result/1`。ツールが、人向けのメッセージではなく、文書化されたファイルを読めるようにするためである。根拠は [P10 M1 の提案書](../notes/p10-m1-proposal.ja.md)にある。

**書く時点。** driver を通って終わるすべての終わり方で、kirimasim の最後の処理として 1 回だけ書く。シミュレーションが始まる前に実行が終わったとき、上限で終わったとき、1 回目の SIGINT のときも書く。実行の途中では何も書かない。

**段階。** ファイルには、最後に実行した段階を書く。求められた位置で終わる実行（`parse`、`--dump-sir`）は、届いた段階を、終了コード 0 とともに書く。

| `stage` | 実行した内容 | 終わりうる終了コード |
| --- | --- | --- |
| `command_line` | オプションの読み取り | 2 |
| `vpi_load` | `--vpi` のファイルの読み込み | 2、6 |
| `sir_load` | 保存した SIR の読み込み（`--load-sir`） | 2 |
| `elaboration` | slang による構文解析とエラボレーション | 2 |
| `lowering` | SIR の生成とその検証 | 未対応の構文は 2、検証器のエラーは 3 |
| `native_build` | ネイティブのモジュールのビルドまたは読み込み | 2 |
| `simulation` | 実行 | 5 節のすべてのコード |

**フィールド。** この順に書く。

| フィールド | 内容 | 書く場合 |
| --- | --- | --- |
| `schema` | `kirimasim.result/1` | 常に |
| `tool` | 名前、版の行（4 節）の版とコミット、slang のピン | 常に |
| `args` | 与えられたとおりの順序のコマンドライン。版の行が写すものと同じ | 常に |
| `seed` | `--seed` の値。指定がなければ 0 | 常に |
| `stage` | 最後に実行した段階（上の表） | 常に |
| `exit_code` | プロセスが終わるときのコード | 常に |
| `end.reason` | SCHEDULER_SPEC.md の 16.2 節の名前。`sim.end_reason` と同じ | `stage` が `simulation` のとき |
| `end.time` | 最後のシミュレーション時刻。設計の精度での刻み数（10 進の文字列）、精度、4 節の書き方の文字列 | `stage` が `simulation` のとき |
| `reports` | 実行された `$info`・`$warning`・`$error`・`$fatal` の呼び出しの数（重さごと）と、`assertion_failures` | `stage` が `simulation` のとき |
| `diagnostics` | エラボレーションと SIR の生成のエラーと警告の数 | エラボレーションを実行したとき |
| `first_error` | 最初のエラー。`kind` は、重大度のタスクなら `error` か `fatal`、設計が起こす実行時の誤りなら `runtime`、slang の診断なら `input`、未対応の構文なら `unsupported`、そのほか `command_line`、`native_build`、実行を終わらせた上限の `limit`、`internal`。`message`。位置があるときは `file`、`line`、`column`。実行中のエラーには `scope` と `time` | エラーがあったとき |
| `files` | `--wave` と `$dumpfile` の波形ファイル（パスは与えられたとおり）と、カバレッジのファイル（できてから） | 常に（空のこともある） |
| `timing` | プロセスの実時間と CPU 時間（秒） | 常に |

```json
{
  "schema": "kirimasim.result/1",
  "tool": {"name": "kirimasim", "version": "0.3.0", "commit": "0123456789ab", "slang": "8970e0b1"},
  "args": ["--top=tb", "--seed=7", "--result=out/r.json", "core.sv", "tb.sv", "+mode=3"],
  "seed": 7,
  "stage": "simulation",
  "exit_code": 1,
  "end": {"reason": "fatal", "time": {"steps": "120000", "precision": "1ps", "text": "120 ns"}},
  "reports": {"info": 0, "warning": 2, "error": 1, "fatal": 1, "assertion_failures": 0},
  "diagnostics": {"errors": 0, "warnings": 3},
  "first_error": {
    "kind": "fatal", "message": "checksum mismatch",
    "file": "tb.sv", "line": 42, "scope": "tb.u_chk",
    "time": {"steps": "120000", "precision": "1ps", "text": "120 ns"}
  },
  "files": {"waveforms": ["out/w.fst"], "coverage": []},
  "timing": {"wall_s": 1.25, "cpu_s": 1.21}
}
```

- **数え方。** `assertion_failures` は、else のない `assert`・`assume` の失敗を数える。それぞれ `$error` としても数える（SYSTEM_TASKS.md の 10.1 節）。else のあるアサーションの失敗は数えない。これらの回数は回数カウンタではなく、`--stats=json` には入れない（PERFORMANCE.md の 3 節）。
- **由来のない SIR の再生。** スキーマ `kirimasim.result/1` の `reports.assertion_failures` は、実行したすべての `$error` の由来が分かるときは整数とする。由来が不明な `$error`（SIR_SPEC 9 節）を 1 回でも実行した場合、この項目は JSON の `null` とする。未実行の呼び出しは正確さに影響しない。重大度別件数、`first_error`、`--fail-on-error` と終了コードは従来の規則に従う。ソースから保存済み SIR を作り直せば正確な件数が得られる。
- **変わってよいもの。** 入力、オプション、種が同じ 2 回の実行で値が変わるオブジェクトは、`timing` だけである。`timing` と `args` を除いて、ファイルは第 1 層と第 2 層で同じになる。
- **時刻。** 時刻の刻み数は文字列にする。時刻は、JSON の数値が正確に持てる範囲を超えることがある。
- **安定性。** 読む側は、知らないキーを無視する。同じスキーマ番号のままでは、キーを削除せず、意味も変えない。キーを足しても番号は変えない。
- **計算機を示す情報を入れない。** kirimasim は、ホスト名とユーザー名を足さない。パスは与えられたとおりに現れる。
- **原子的な書き込み。** ファイルは、同じディレクトリに `<file>.tmp` として書き、書き終えてから `<file>` に名前を変える。ディレクトリが存在しないか、書き込めないパスは、コマンドラインの誤りとして、実行が始まる前に見つける（コード 2）。
- **最後にファイルを書けなかったとき。** ほかの報告（2.3 節）と同じく、`kirimasim: error: cannot write result file <file>` を出してコード 2 で終わる。実行そのもののコードが 0 でないときは、そのコードを残す。
- **ファイルを書かない場合。** `--result` を読む前にコマンドラインが誤っていたとき、2 回目の SIGINT（SCHEDULER_SPEC.md の 16.2 節）、プロセスが強制終了されたか異常終了したとき。読む側は、ファイルがないことを、kirimasim が最後まで動かなかった実行として扱う。

## 3. 出力の行き先

- **標準出力：** 設計が出すもの（`$display`、`$write`、`$strobe`、`$monitor` など）だけを書く。テストスイートは標準出力だけを比べる（TEST_SUITE.md）。例外は `--dump-sir` の SIR と、`--stats=json` の JSON（最後に書く）。
- **標準エラー：** kirimasim 自身のメッセージ（診断、版の行、終了の理由の行など）をすべて書く（SYSTEM_TASKS.md の 2 節）。標準エラーに書く前に、標準出力を流す。

## 4. kirimasim 自身のメッセージ

- 形は `kirimasim: <種類>: <内容>`。種類は `error`、`warning`、`note`、`info` のどれかで、kirimasim 自身の不具合には `internal error` を使う（コード 3。RUNTIME_ABI.md の 9.3 節）。ソースの位置があるものは、slang の診断と同じ `<ファイル>:<行>:<列>: <種類>: <内容>` の形にする。
- **版の行：** 実行の冒頭に、版、コミット、オプション、シードを 1 行で標準エラーに書く（あとから同じ条件で再現するため）。例：`kirimasim: info: kirimasim 0.1.0 (commit 0123456789ab) seed=0 args: --top=tb a.sv`。`args:` の前に `seed=<n>` を置き、`--seed` が無ければ 0 とする（2026-10-18 に直した、承認済み。オプションがまだ無いのに、例にシードが入っていた。シードは 2026-10-21 に `--seed` とともに足した、承認済み）。標準出力には書かないので、テストスイートで取り除く必要は無い。
- **規格どおりでない初期値（2026-10-19 に承認）：** `--init-values` が `x` でないときは、版の行の次にもう 1 行書く：`kirimasim: note: --init-values=<値>: 4-state variables with no initial value start as <値>, not x (VALUE_SEMANTICS.md 1.4)`。目立つように、版の行に含めず別の行にする。版の行と同じく標準エラーに書き、テストスイートは比べない。
- **終了の理由の行：** 終わるときに、理由と時刻を 1 行で標準エラーに書く。例：`kirimasim: info: finish at 120 ns`。`$finish(0)` と `$stop(0)` のときは書かない（SCHEDULER_SPEC.md の 16.2 節）。
- **時刻の書き方（2026-10-16 に承認）：** 整数と単位を空白 1 つで区切って書く。単位は `s`、`ms`、`us`、`ns`、`ps`、`fs` のうち、その時刻を整数で正確に表せる最も大きいもの（例：精度 1ps で 120000 刻みなら `120 ns`、1500 刻みなら `1500 ps`）。時刻 0 は、設計全体の精度の単位で書く（精度 1ps なら `0 ps`、10ps なら `0 ps`）。丸めないので、表示から刻みの数を正確に戻せる。

## 5. 終了コード

SCHEDULER_SPEC.md の 16.2 節の表と同じ。理由の名前は `--stats=json` にも同じ名前で入れる。

| コード | 理由 | 意味 |
| --- | --- | --- |
| 0 | finish、quiescent、stop | `$finish`、イベントが尽きた、`$stop`。`--max-time-ok` 付きの time_limit も 0 |
| 1 | fatal | `$fatal`。`--fail-on-error` を付けたとき、コード 0 で終わるはずだった実行で `$error` が 1 件以上（理由は元のまま）。`--stop=error` 付きの `$stop` も 1（理由は stop のまま。2026-10-19 に承認） |
| 2 | error | コマンドラインや入力の誤り（構文エラー、未対応の構文を含む）、または設計が起こす実行時の誤り（SCHEDULER_SPEC.md の 16.2 節） |
| 3 | internal | kirimasim の内部エラー（SIR の検証器の失敗など）。設計の誤りには使わない |
| 4 | time_limit、wall_time_limit | `--max-time` に達した。`--max-wall-time` が過ぎた（2.7。2026-10-19 に承認） |
| 5 | zero_time_limit | 時刻が進まないまま上限に達した |
| 6 | resource_limit | リソース上限に達した（2.7。2026-10-19 に承認） |
| 130 | interrupted | SIGINT |

- **未対応の構文：** P1 の途中では、まだ実装していない構文が多い。SIR を作るときに未対応の構文に会ったら、その位置を示す診断を出してコード 2 で終わる（設計仕様書の終了コードの表の 2 のとおり）。黙って無視しない。
- **設計が起こす実行時の誤り（2026-10-18 に追記。承認済み）：** 設計が実行中に起こす誤りは、その文の位置を示す 1 行を標準エラーに出し、コード 2 で終わる（SCHEDULER_SPEC.md の 16.2 節）。コード 3 は kirimasim 自身の不具合だけに使う。

## 6. 未確認・後で書くこと

- `--diag-format=json` の項目と、診断の ID の体系（M7。RUNTIME_ABI.md の `kirima_status` と一緒に）。
- **名前の付け方（2026-10-19 に承認。M7 で確定）：** kirimasim 自身の診断には、slang の警告の名前と同じ形で、小文字をハイフンでつないだ `kirima-<語>` の名前を付ける（例：`kirima-zero-time-loop`）。こうすると `-W<名前>`、`-Wno-<名前>`、`-Werror=<名前>`（2.1）が slang の名前と同じように受け取り、接頭辞で slang の診断と分けられる。実行時の誤りと上限は消せない。上限は上げることだけができる。これまでに付けた名前と、それぞれの元の項目は、UNSPECIFIED_BEHAVIOR.md の 7.3 節に挙げる。
