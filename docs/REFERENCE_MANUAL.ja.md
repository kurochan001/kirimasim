# kirimasim リファレンスマニュアル

[English](REFERENCE_MANUAL.md) · 日英で食い違う場合は英語版を正本とします。

0.7.0 のコマンドラインと実行時の動作を説明します。検証済みの言語機能は[P1の対応一覧](P1_SUPPORT.ja.md)を参照してください。
その後の `main` の修正は[変更履歴の未リリース欄](../CHANGELOG.ja.md)にあります。
導入手順と最初の実行は[ユーザーマニュアル](USER_MANUAL.ja.md)を参照してください。

以下のオプション表は、この版が受理するインターフェースを示します。詳細仕様書には
予定の作業も含まれるため、それらは[未実装のインターフェース](#未実装のインターフェース)に
分けています。別のビルドでは`--version`と`--help`を確認してください。

## 目次

- [起動形式と表記](#起動形式と表記)
- [コマンドラインオプション](#コマンドラインオプション)
- [言語と実行のリファレンス](#言語と実行のリファレンス)
- [システムタスク・関数・メソッド](#システムタスク関数メソッド)
- [波形のリファレンス](#波形のリファレンス)
- [出力・診断・統計](#出力診断統計)
- [終了と終了コード](#終了と終了コード)
- [未実装のインターフェース](#未実装のインターフェース)
- [コマンドの実行例](#コマンドの実行例)
- [根拠と関連文書](#根拠と関連文書)

## 起動形式と表記

```text
kirimasim [options] <file>... [+plusarg]...
kirimasim parse [options] <file>...
kirimasim inspect [入力オプション] <file>... [--instance=<path>] [--depth=<n>|all] [--format=text|json]
kirimasim --load-sir=<file> [実行オプション] [+plusarg]...
kirimasim lib-create [options] --out-dir=<dir> <file>...
kirimasim --help | -h
kirimasim --version
```

| 形式 | 動作 |
| --- | --- |
| サブコマンドなし | 設計をコンパイルして検証し、選んだ層で実行します。既定は 4 値の VM です。 |
| `parse` | 前処理・構文解析・型検査・エラボレーション。SIRへの変換とシミュレーションは行わない |
| `inspect` | ソースをエラボレートし、SIR への変換やシミュレーションを行わずに階層を表示します。`--instance` 省略時はすべてのトップが起点です。`--instance=<path>` は複数指定できます。`--depth=0`（既定）は起点のみ、`--depth=all` は子孫もすべて表示します。既定はテキストで、`--format=json` は標準出力に [`kirimasim.introspect/1`](spec/INTROSPECTION_SPEC.ja.md) を書きます。実行オプションや存在しないパスを渡すと終了コードは 2 です。 トップ以外では、選択範囲の外でも親インスタンスを `parentPath` で示します。文字列パラメータは `valueHex` があれば 16 進数から元のバイト列を復元し、なければ `value` を UTF-8 に符号化します。 |
| `--load-sir=<file>` | ソースの代わりに[形式 1 の設計](#saved-sir)を読み込み、検証します。 |
| サブコマンドなしで`--dump-sir` | SIRを生成・検証し、テキストを出力してシミュレーション前に終了 |
| `lib-create` | ソースからのビルドで、1 つのトップモジュールをコンパイルし、その DPI-C のライブラリを `--out-dir` に書く。SystemVerilog のホストがトップの代わりにコンパイルするラッパーのモジュール `<name>.sv`、`<name>.h`、共有ライブラリ `lib<name>.so`（Linux）または `lib<name>.dylib`（macOS）、`lib<name>.a`。入力オプション、`--state`、`--tier=vm\|native`、`--seed`、波形のオプション、`--lib-name` を受け付け、そのほかの実行のオプションは受け付けない。ライブラリに入れられない構文は、その位置のエラーで、終了コード 2（[CLI.md 1](spec/CLI.ja.md)、[LIB_EXPORT_SPEC](spec/LIB_EXPORT_SPEC.ja.md)） |
| `--help`、`-h` | 起動形式と受理するオプションを標準出力へ表示。入力ファイルは不要 |
| `--version` | バージョン、ソースのコミット、コンパイラの識別情報を標準出力へ表示。入力ファイルは不要 |

`parse`は入力オプションやソースパスより前に置いてください。成功が示すのは
フロントエンドでの受理であり、すべての構文が実行できるという意味ではありません。
シミュレーションを行わないモードでは、実行用オプションに実行時の効果はありません。
`parse`と併用した`--dump-sir`は、処理をSIR生成へ切り替えません。

`lib-create`も先頭に置いてください。ホストは、ラッパーの`<name>.sv`をトップのソースの代わりに
自分のソースとともにコンパイルし、共有ライブラリを DPI-C のライブラリとして読み込みます。
kirimasim をホストにするときは`-sv_lib <dir>/lib<name>`で渡します。ライブラリの各インスタンスは、
波形をそれぞれ自分のファイルに書きます（[WAVEFORM 8](spec/WAVEFORM.ja.md)）。

本書の`<name>`は置き換える値、`a|b`は選択肢を表します。山括弧や縦棒をそのまま
入力しません。短いオプション`-I`・`-D`・`-y`は引数の連結形・分離形を受理します。
`-f`は分離形、`--top`は`--top=name`・`--top name`の両方に対応します。
以下の、それ以外の値付き長形式オプションは`=`が必要です。

空白・引用符・ワイルドカードを含むシェル引数は、引数全体を引用符で囲んでください。
未知のオプションや不正な引数は入力エラーで、通常は終了コード2です。
オプション終端を表す`--`には未対応です。`-`で始まるソース名には`./-design.sv`のような
パスを使ってください。

特記しない限り、整数の上限値・シードには`0`から`18446744073709551615`までの
10進整数を指定します。符号、小数、単位、区切り文字は受理しません。
`--max-time`には別の時刻値の書式があります。

## コマンドラインオプション

### 入力オプション

| 書式 | 既定値 | 意味 |
| --- | --- | --- |
| `-f <file>` | 指定なし | コマンドファイルからフロントエンド向けの引数を読む |
| `-I<dir>`、`-I <dir>` | ユーザーパスの追加なし | インクルードの探索先を追加 |
| `+incdir+<dir>` | ユーザーパスの追加なし | 既存のインクルードパス指定形式 |
| `-D<name>[=<value>]`、`-D <name>[=<value>]` | マクロの追加なし | マクロを事前定義。値の省略は`1` |
| `+define+<name>[=<value>]` | マクロの追加なし | 既存のマクロ定義形式 |
| `-y<dir>`、`-y <dir>`、`--libdir=<dir>` | ライブラリパスの追加なし | 未解決の定義をライブラリファイルから探索 |
| `+libext+<ext>` | `.v`と`.sv` | `+libext+.custom`のように探索する拡張子を追加 |
| `--top=<name>`、`--top <name>` | 自動選択 | トップモジュールまたはソース内のconfigを選択。複数回指定可能 |
| `-W<name>`、`-Wno-<name>`、`-Werror[=<name>]` | slangの既定値 | フロントエンドの警告名と重大度を指定順に渡す。実行時エラー・上限の無効化には使わない |
| `--compat=default\|vcs\|all` | `default` | 固定版フロントエンドのプロファイルを選ぶ。実行のwriter制約は保つ |
| `--timescale=<unit>/<precision>` | `1ns/1ns` | timescaleを持たないデザイン要素に既定値を設定 |
| `--max-hierarchy-depth=<n>` | 128 | フロントエンドのインスタンス階層の深さの上限 |
| `--max-generate-steps=<n>` | 131072 | フロントエンドのgenerate評価の手順数の上限 |
| `--max-constexpr-depth=<n>` | 128 | フロントエンドの定数関数呼出しの深さの上限 |
| `--max-constexpr-steps=<n>` | 1000000 | フロントエンドの定数評価の手順数の上限 |
| `--error-limit=<n>` | 20 | 「too many errors」で止まるまでに報告するフロントエンドのエラーの数。0は上限なし |
| `--single-unit` | ファイルごとに別のコンパイル単位 | コマンドラインのすべてのファイルを、与えた順に1つのコンパイル単位にする |

これらの入力オプションは、通常実行と`parse`の両方に適用します。

**パスとコマンドファイル。** `-f`内のパスは、ファイルリスト自身の配置先ではなく、
プロセスの作業ディレクトリが基準です。内容はフロントエンド向けの引数であり、
シェルコマンドではありません。kirimasimの実行オプションと実行時プラス引数は、
実際のコマンドラインに置いてください。実行時のファイルタスクも作業ディレクトリを
基準にします。インクルードパスは`$fopen`や`$readmemh`の探索先を変えません。

**includeの探索。** includeを書くソース自身のディレクトリを先に探索し、その後で
ユーザーの指定順に探索します。`-I`と`+incdir+`を混在させても順序を保ちます。
`-I`はモジュールライブラリの探索先を追加しません。ディレクトリ引数の不足・空文字列は
入力エラーです。

**マクロ。** `-DFLAG`は`-DFLAG=1`と同じで、`-DFLAG=`は空の置換文字列を明示します。
`-D`の値に含まれる`+`や2個目以降の`=`は保持します。空のマクロ名はエラーです。
固定版フロントエンドは、指定形式が混在しても同名マクロの最初の事前定義を保持します。
値なしの定義の既定値はシミュレータ間で共通ではないため、共有するコマンドでは
`-DFLAG=1`など、値を明記してください。

**ライブラリ。** ライブラリのディレクトリはインクルードパスを追加しません。
たとえば、未解決のモジュール`counter`に対して`-y`のディレクトリから`counter.sv`を
読み込めます。ライブラリのソースは、追加のトップとして自動インスタンス化されません。
既存のフロントエンドの解決規則と`+libext+`に従って探索します。
拡張子を追加しても、組み込みの`.v`と`.sv`は探索対象に残ります。

**トップ選択。** `--top`なしでは、ソース内にトップのconfig（ほかのconfigが使わない
もの）が1つあればそれを選び、複数なら明示的な選択を求めます。`--top=<モジュール>`は、
design文でそのモジュールを名指すトップのconfigがちょうど1つあれば、それを使います。configがなければ、ほかからインスタンス化されていない
モジュールをフロントエンドが選びます。同名のモジュールがある場合も含め、configを
明示するには`--top=cfg:config`を使います。選択とバインディングにはフロントエンドの
制約が適用されます。

**言語の版。** フロントエンドはIEEE 1800-2023に固定しています。言語の版を選ぶ
オプションは未実装です。ソースの`timeunit`・`timeprecision`・`` `timescale``は、
コマンドラインで指定する既定値より優先します。

### フロントエンドの互換モード

省略/`default`は厳格なIEEE 1800-2023の既定です。`vcs`・`all`は固定版slangのプロファイルを
そのまま渡し、プロジェクト独自のモードは設けません。フロントエンドの受理と診断を変えますが、
言語の版・実行時の値・schedulerの契約は保ちます。`vcs`は明示したincludeパスをソースの場所より先に
探索し、`all`はソースの場所を先に探します。検査した直接/引数ファイルの両経路で、最後のenum値を保ちます。
通常parseで受理されても、実行の部分集合では拒否する形があります。診断を緩めたwriter競合は
変換前に終了2、実際の検証器の不具合は内部エラー3にします。
[全プロファイル・検査した形・境界](notes/compatibility-execution.ja.md)を参照してください。

### フロントエンドのエラボレーション上限

上表の4種の既定値は、固定版slangの値です。CLI 2.1に従ってオプションをそのまま渡し、
数値の構文とソース位置付きの診断はslangに任せます。実行・`parse`・`--dump-sir`に適用し、
シミュレーション開始前に判定します。上限による拒否はコンパイルエラー（終了2）で、
実行中の時刻・命令回数の上限とは独立しています。これらの0は無制限の指定ではありません。
実用的な有限値を指定してください。固定版フロントエンドでは `--max-hierarchy-depth=4294967295` で
浅い階層も拒否する境界を観測しています。直接の重複指定はエラー、引数ファイル内では
固定版フロントエンドが最初の指定を保ちます。[範囲・証拠・境界](notes/elaboration-limits-execution.ja.md)を参照してください。

### シミュレーション時刻と値の選択

| 書式 | 既定値 | 意味 |
| --- | --- | --- |
| `--max-time=<time>` | ユーザー指定の時刻上限なし | 境界時刻以下のイベントを処理した後、`time_limit`で終了 |
| `--max-time-ok` | 無効 | `time_limit`の終了コードを4から0へ変更 |
| `--mintypmax=min\|typ\|max` | `typ` | 遅延を含む`min:typ:max`式の分岐を選択 |
| `--seed=<n>` | `0` | `$urandom`・`$urandom_range`・`randcase`・`randsequence`・`shuffle`と独立した初期値乱数の既定シード |
| `--collect=pressure\|every-safe-point` | `pressure` | 0.6.2 からは、既定で VM のヒープが前回の回収直後の 2 倍に増えると回収します。デバッグ用の `every-safe-point` では、ルートや記憶域に変更があったセーフポイントごとに回収します。 |
| `--init-values=x\|zero\|one\|random` | `x` | 初期値のない4値整数のソース変数と新規メモリ要素の既定値 |
| `--stop=finish\|ignore\|error` | `finish` | `$stop`の動作を選択 |
| `--autoflush` | 無効 | stdout向けのdisplay・write・strobe・monitorタスクごとにフラッシュ |

`--max-time`には、0以上の10進数と、直後に`s`・`ms`・`us`・`ns`・`ps`・`fs`のいずれかを
指定します。小数も使え、例は`10us`・`1.5ns`・`0ns`です。数値と単位の間に空白は置きません。
デザイン全体の時間精度で最近傍に丸め、ちょうど半分は0から遠い方向へ丸めます。
桁あふれは入力エラーです。`0ns`は時刻境界であり、上限の無効化ではありません。
境界の前にデザインが終了したり、イベントが尽きたりする場合もあります。

`--max-time-ok`が変えるのは`time_limit`の終了コードだけです。実時間、時刻が進まない処理、
資源上限、設計エラーの終了結果は変えません。

`--stop=finish`は理由`stop`・終了コード0で終了し、`ignore`は呼び出し元へ戻り、
`error`は理由`stop`・終了コード1で終了します。`--seed`はソースで明示したシードや、
別に定めた`$random`・`$dist_*`のシード規則を置き換えません。

`--init-values`は変数・メンバーの明示初期値、ネット、2値変数、不正な読み出し・
空のpop・条件式のfallbackの既定値を保ちます。static記憶域は1回、自動変数は宣言時、
automatic outputと関数の戻り値変数は呼出しごとに初期化します。動的配列の構築では
コピーした先頭部分を保ち、新規の末尾だけを初期化します。`random`は`--seed`から
始める専用のSplitMix64系列を使い、`$random`・`$urandom`を消費しません。
X以外を選ぶと版の行の直後に[規定の注記](spec/CLI.ja.md#4-kirimasim-自身のメッセージ)を出します。
`parse`はエラボレーションだけを行い、`--dump-sir`は初期化命令を実行せず表示します。
どちらも注記は出しません。

### P3 の実行オプション

既定は静的アイランドを有効にした 4 状態 VM です。ソース入力と保存済み SIR のどちらでも同じ実行層を選べます。

| オプション | 動作 |
| --- | --- |
| `--tier=vm`・`auto`・`native` | VM は SIR を解釈します。`auto` と `native` は対応する RTL の C++ を生成し、生成未対応の本体を VM で実行します。`auto` は、コンパイラが見つからず `--tier-check` が無効なら VM で実行します。ネイティブのビルド・読み込みのエラーは終了コード 2 です。 |
| `--tier-check` | 生成コードの書き込み、予約したノンブロッキング代入、ループ変数の集約処理を、同じ状態モードの VM と照合します。 |
| `--state=4`・`--state=2` | 既定の 4 状態は X/Z を保持します。2 を指定すると 2 状態近似になります。 |
| `--disable-pass=islands`・`--enable-pass=islands` | アイランド実行を無効化・有効化します。複数回指定すると最後の指定が有効です。 |
| `--sim-threads=<n>` | シミュレーションを進めるスレッド自身を含む実行スレッド数の上限です。既定は 1、範囲は 1〜4294967295 です。native のアイランド内で独立性を確認できた処理を並列実行できます。VM と層間照合は逐次実行です。ソースか保存 SIR の実行時に 1 回指定します。[スレッドの規則](spec/CLI.ja.md) |
| `--report-islands=<file>`・`--report-state-opt` | 前者は各プロセスの所属・除外理由をファイルに、後者は記憶域の判定と島の評価回数を標準エラーに出します。 |
| `--report-tier=<file>` | シミュレーション終了後、各 SIR プロセスの生成 C++ 呼び出し回数、VM への進入回数と実行命令数、生成できなかった理由を JSON Lines に出力します。通常実行での生成呼び出しは `native_calls`、`--tier-check` 中の生成呼び出しは `check_native_calls` です。 |
| `--report-fusion=<file>` | 1 回の実行後に、融合領域の実行と通常経路への切り替えを版付きの JSON に記録します。構文解析、SIR の出力、競合探索とは併用できません。 |
| `--cxx=<実行ファイル>`・`--cache-dir=<ディレクトリ>` | ネイティブコンパイラと生成モジュールのキャッシュを選びます。 |
| `--public=<パターン>`・`--preserve=none`・`ports`・`all` | 一致する名前を公開するか、保持する信号を選びます。`--preserve=ports` はソースのコンパイル時に指定し、保存済み SIR にその印を残します。 |
| `--race-check=<n>`・`--race-seed=<n>`・`--race-nba` | イベントの順序を変えて競合を探索します。シードを指定でき、NBA の順序も探索対象に加えられます。 |

### 実行と資源の上限

| 書式 | 既定値 | 数えるもの・結果 |
| --- | --- | --- |
| `--max-zero-delay=<n>` | `1000000` | 1タイムスロット内でActive・Reactiveへイベントを移した回数。`zero_time_limit`・終了コード5 |
| `--max-slot-events=<n>` | `100000000` | 1タイムスロット内の全領域で実行したイベント。`zero_time_limit`・終了コード5 |
| `--max-steps=<n>` | `1000000000` | 1プロセスが待機せず連続実行した第1層の命令。`zero_time_limit`・終了コード5 |
| `--max-procs=<n>` | `1000000` | 実行時に生成された未終了の子プロセス。`resource_limit`・終了コード6 |
| `--max-call-depth=<n>` | `10000` | プロセスごとのtask/function呼び出しの深さ。`resource_limit`・終了コード6 |
| `--max-wall-time=<seconds>` | `0` | コンパイルを除く実行中の経過秒数。整数秒。`wall_time_limit`・終了コード4 |
| `--max-scc-iter=<n>` | `65536` | 両方の実行層でアイランド内の帰還を反復する上限。0 で無効。上限に達すると終了コード 5。 |

最初の4つの回数上限と実時間の上限は、0で無効になります。`--max-call-depth`は正の値が
必要です。要求するスタック量を確保できなければ起動時に終了コード2となる場合もあり、
実行中に残りのスタックを使い切る場合は資源上限です。`--max-steps`は実行全体の
命令数予算ではありません。

`--max-procs`は、登録済みでまだ動いていないものや待機中のものを含む、実行時に生成された未終了の子プロセスを
数えます。エラボレーション時の静的プロセスや、子の終了後に保持する記録は除外します。
上限を超える子は、実行を開始する前に登録を拒否します。

実時間の上限は静的初期化を含む実行中の安全な地点で検査し、ホスト側で止まった処理を
強制的に中断するものではありません。`final`は期限切れの実時間予算を適用せず完了させます。
上限を増やしたり無効化したりしても、未実装の言語機能は有効になりません。

### 診断と内部の確認

フロントエンドのエラー・未対応のSIR変換・実行中の失敗は発生段階が異なり、[デバッグガイド](DEBUGGING.ja.md#失敗する段階を特定する)で切り分け方を確認できます。

| 書式 | 既定値 | 意味 |
| --- | --- | --- |
| `--bounds-check=off\|warn` | `off` | 不正なpacked選択と固定unpacked配列の添字を実行時に検査 |
| `--cond-x=off\|warn\|error` | `off` | 実行時の`if`・`?:`条件と`case`選択式に含むX/Zを検査 |
| `--report-pulses` | 無効 | 慣性遅延が取り消した保留中の変化と、モジュールパスの出力が取り除き、取り消し、x に変え、x として示した各パルスを、ソース位置付きの注記として報告 |
| `--timing-checks=on\|off` | `on` | `off` はタイミングチェックなしで実行する。チェックを評価せず、通知変数も書かず、`$setuphold` と `$recrem` の遅延信号は元の信号に従う。`on` ではチェックを評価し、違反ごとに報告する（[P6 M3](notes/p6-timing-checks-execution.ja.md)）。[CLI 2.2 節](spec/CLI.ja.md) |
| `--negative-timing-checks=on\|off` | `off` | `on` では `$setuphold` と `$recrem` の負の制限値に遅延信号を与える。端子の各ビットを負の制限値が求める最小の量だけ遅らせ、チェックは遅延信号の上で走る（[P6 M4](notes/p6-negative-limits-execution.ja.md)）。`off` は負の制限値を 0 として使い、このオプションを名指す警告を出す。`--timing-checks=off` が優先する。[CLI 2.2 節](spec/CLI.ja.md) |
| `--pulse-reject=<percent>`、`--pulse-error=<percent>` | `100`、`100` | `PATHPULSE$` のないモジュールパスの遷移の各遅延の reject と error の制限値を、遅延に対する百分率で与える。それより狭いパルスは取り除くか、x に変える。error の百分率が reject の百分率より小さいとエラー（[P6 M2](notes/p6-pulse-control-execution.ja.md)）。[CLI 2.2 節](spec/CLI.ja.md) |
| `--pulse-style=on-event\|on-detect` | 宣言による | すべてのモジュールパスの出力が、`pulsestyle_onevent` と `pulsestyle_ondetect` の宣言に代わり、この様式でパルスを x に変える。[CLI 2.2 節](spec/CLI.ja.md) |
| `--show-cancelled=on\|off` | 宣言による | すべてのモジュールパスの出力が、`showcancelled` と `noshowcancelled` の宣言に代わり、負のパルスを x として示すか、取り消す。[CLI 2.2 節](spec/CLI.ja.md) |
| `--timing-violations=warn\|fail` | `warn` | タイミング違反ごとに警告を出す。`fail` ではエラーとして出し、成功するはずの実行を終了コード 1 で終える。[CLI 2.2 節](spec/CLI.ja.md) |
| `-sv_root directory`・`-sv_lib stem`・`-sv_liblist file` | 作業ディレクトリ、ライブラリ指定なし | シミュレーション用の DPI-C 共有ライブラリを読む。ライブラリ名の拡張子は省略する。リスト内の項目を直接指定した項目より先に読む。[CLI 2.2 節](spec/CLI.ja.md#dpi-c-の共有ライブラリ) |
| `--vpi=<file>` | 無効 | 指定順にプラグインを読み込みます。[VPI 呼び出しとオブジェクトへのアクセス](spec/VPI_SPEC.ja.md)と[プラグインの準備](USER_MANUAL.ja.md#vpi-plugin)を参照してください。 |
| `--dump-sir` | 無効 | シミュレーションの代わりに検証済みSIRを標準出力へ表示 |
| `--result=<file>` | 無効 | 終了時に[実行結果の JSON](spec/CLI.ja.md#28-結果ファイル2026-11-29-に承認) を書き出す（`kirimasim.result/1`）。旧 SIR で由来不明の `$error` を実行すると `reports.assertion_failures` は `null` |
| `--coverage=<file>` | 無効 | ビンごとのヒット数とインスタンスごとの達成率を JSON に書く。出力先は実行結果の `files.coverage` に記録する |
| `--coverage-root=<dir>` | 作業ディレクトリ | `sources` の名前をこのディレクトリからの相対パスで書きます。存在するディレクトリを 1 回だけ指定できます。範囲外の名前は空文字列になります。設計が出力先を指定した場合にも適用します。 |
| `--code-coverage=<kinds>` | 無効 | `line`、`branch`、`toggle`、`expression`、`fsm` から重複なく選び、カンマ区切りで 1 回指定します。実行時は `--coverage=<file>` が必要です。ソースからの `--dump-sir=1` では件数を出力せず計測の指定を保存します。再実行時も同じ種類と範囲の起点を指定します。 |
| `--coverage-scope=<instance>` | 全トップ | 指定したインスタンスと子孫を含めます。複数指定するとその和を取ります。コードカバレッジの指定が必要で、機能カバレッジの範囲は変わりません。[使用例](USER_MANUAL.ja.md#code-coverage) |
| `--randomize-fail=warn\|error` | `warn` | 解のない呼び出しで警告を出す。`error` はシミュレーションを終了コード 2 で終える |
| `--assert-incomplete=ignore\|warn\|fail` | `ignore` | 終了時に未完了の並行プロパティの件数を表示する。`warn` で警告、`fail` でエラーを表示し、ほかに失敗がなければ終了コードを1にする |
| `--fail-on-error` | 無効 | `$error` を1件以上報告したとき、終了コード 0 を 1 にする |
| `--stats=json` | 無効 | 標準出力の最終行にカウンタのJSONを追加 |

**結果ファイルの確認手順**

1. `first_error` に位置情報があれば、`first_error.file` の `first_error.line` 行目を開きます。エラーとカバレッジの行番号と列番号はどちらも 1 始まりで、列はバイト単位です。タブは 1 バイト、UTF-8 の文字は符号化したバイト数で数えます。`first_error.column` がなければ行だけを使います。エディターが 0 始まりの UTF-16 位置を使う場合は、行頭から指定バイトの直前までの文字列を UTF-16 のコード単位で数えます。
2. `--result` と `--coverage` を併用した場合は、`files.coverage[i]` が指すファイルの末尾の改行を含む全バイトから SHA-256 を計算し、小文字の 16 進数 64 桁で `files.coverage_sha256[i]` と照合します。一致しなければ、記録した出力とファイルの内容が異なります。古い結果やカバレッジの出力に成功しなかった実行では、ダイジェストの配列が省略されることがあります。その場合、結果ファイルから同一性は確認できません。

範囲の警告はソース位置ごとに1回出し、最後にアクセス回数を表示します。読み・書き・NBAの
値を変えず、すべてのコンテナ操作を検査するものでもありません。不正なキュー要素への
書き込みには別の必須警告があり、`--bounds-check=off`でも出ます。不正な書き込みで
記憶域の値は変わりません。

`--cond-x=warn`はソース位置ごとに1回報告して評価回数を数え、`error`は最初の報告を
設計の実行時エラーとして終了コード2で停止します。式の値と分岐の選択は維持します。

`--report-pulses`は、異なる値の再評価が慣性遅延の保留中の変化を取り消すたび、
標準エラーへ注記を1件出します。連続代入・ゲート・UDP・強度の起点と遅延付きの
受動辺の導通を対象にします。ソース位置と取消時刻を設計の精度で正確に表示し、
`$timeformat`は適用しません。同じ保留値、確定した更新、transport NBA、実行終了時の
後片付けは報告しません。同じソース位置の繰り返し取消しも毎回報告します。
`parse`と`--dump-sir`はフラグを受け付けますが、実行・パルス報告は行いません。

<a id="saved-sir"></a>

### SIR の保存と読み込み

`--dump-sir` と `--dump-sir=0` は診断形式 0 を出力します。`--dump-sir=1` は検証済みの設計を形式 1 で標準出力に書きます。`--load-sir=<file>` はファイルを検証し、既定では VM で実行します。native で実行するには `--tier=native` を指定します。読み込み時はソースファイルとエラボレーションのオプションを指定しません。カウンタは各モードで実行した処理を計測します。

0.6.2 からの形式 1 には次の上限があります。

- テキストは空白やコメントを含むファイル全体で 256 MiB までです。
- リストの全要素が実行環境のメモリ上で占める記憶域は合計 256 MiB までです。
- 各プロセスまたはサブルーチンの一時変数は 1,048,576 個、基本ブロックは 16,384 個までです。

保存時に上限を超えると、実際の大きさと上限を標準エラー出力に示して終了コード 2 を返し、書きかけの設計は標準出力に残しません。入力を読み取れない場合や、不正な形式や未対応の版を読み込んだ場合も、シミュレーション前に終了コード 2 を返します。[CLI 2.3](spec/CLI.ja.md)・[SIR 形式 1](spec/SIR_SPEC.ja.md)

### 波形のオプション

| 書式 | 既定値 | 意味 |
| --- | --- | --- |
| `--wave=<file>.vcd` または `--wave=<file>.fst` | CLIでのダンプ指定なし | コマンドラインの選択で時刻0からVCDまたはバイナリFSTを生成 |
| `--wave-scope=<pattern>[,<pattern>...]` | 対応する全スコープ | 一致した階層スコープとその子孫を選択。複数回指定可能 |
| `--wave-glitches` | 無効 | タイムスロット内の途中の変化も記録 |

波形名は本体部分が空でなく、末尾が `.vcd` または `.fst` である必要があります。
`parse` と `--dump-sir` は指定を受理しますが、波形ファイルを作りません。
スコープのパターンでは`*`が任意の文字列、`?`が1文字を表します。空のパターンは入力エラーです。
ワイルドカードを含む引数は引用符で囲んでください。`--wave`なしでは、スコープと途中変化の
指定をデザイン自身のダンプへ適用します。対応するデータと制御は
[波形のリファレンス](#波形のリファレンス)を参照してください。

### 実行時のプラス引数

`+name`・`+name=value`を、コマンドラインの順序でデザインの`$test$plusargs`・
`$value$plusargs`へ渡します。予約したフロントエンド用の接頭辞`+incdir+`・`+define+`・
`+libext+`は、実行時のプラス引数ではありません。

プラス引数は前処理マクロを定義せず、モジュールパラメータも上書きしません。
`$value$plusargs`は最初の一致を使い、一致しなければ代入先を保ちます。デザイン自身が
引数を読み取って使う必要があります。`parse`はこれらの呼び出しを実行しません。

### VPI でスコープを走査する

`--vpi=<file>` で読み込むプラグインは `<sv_vpi_user.h>` をインクルードできます。`vpi_iterate(vpiInstance, NULL)` は最上位モジュールを、スコープを渡した `vpi_iterate(vpiVariables, scope)` は直下の公開済み変数を列挙します。`vpi_handle(vpiInstance, value)` は値を含むモジュールを返します。走査を途中で終えるときは `vpi_release_handle(iterator)` を呼びます。最後まで走査したイテレータは `vpi_scan` が NULL を返した時点で解放されます。

2 個のハンドルが現在同じオブジェクトを指すかどうかは `vpi_compare_objects(a, b)` で調べます。たとえば、走査で得たビットと添字で得たビットを比較できます。値が等しいだけでは一致しません。範囲外の要素を指す引数は自身とも一致しません。

`logic [15:0] bank [3:1][-2:2]` の場合、添字の配列 `{2, -1, 9}` を `vpi_handle_by_multi_index(bank_handle, 3, indices)` に渡すと `bank[2][-1]` のビット 9 が得られます。要素全体を得るには個数を 2 にします。`vpi_handle(vpiModule, bit_handle)` で、そのビットを含むモジュールを取得できます。

<a id="dpi-scalar-imports"></a>

### DPI-C 関数の import

`import "DPI-C" c_name = function int read_value(input int key);` は、`-sv_lib` で指定したライブラリの C 関数 `int c_name(int key)` を呼びます。ライブラリ名は拡張子を省きます。通常の関数と `pure` 関数で、bit、logic、符号付き・符号なしの byte・shortint・int・longint、shortreal、real、string、chandle を使えます。戻り値は void にもできます。出力と入出力は C のポインター引数です。SystemVerilog は文字列をコピーし、同じ C ポインターには同じ chandle を返します。未解決の関数を呼ぶと、その位置で終了コード 2 になります。

packed 配列、packed struct、packed union は、input・output・inout の引数として使えます。C 側では、2 状態の値に `svBitVecVal*`、4 状態の値に `svLogicVecVal*` を使い、input は `const` にします。先頭の 32 ビットワードが値の下位ビットを表します。1 ビットの packed 配列もポインターで渡します。たとえば `input logic [64:0] data` は、C 側で `const svLogicVecVal* data` として 3 ワードを読み取れます。

packed 値を `svdpi.h` の関数で読み書きするときは、宣言の向きにかかわらず**最下位ビットから数えた位置**を使います。たとえば `svGetPartselLogic(&field, data, 29, 8)` は 29 番から 36 番までを 1 個の `svLogicVecVal` の下位 8 ビットに読み出します。部分選択の幅は 1～32 ビットで、2 語にまたがっても構いません。読み出しは転送先の上位ビットを保ちます。上位をゼロにしたいときは、あらかじめ転送先をゼロで初期化してください。書き込みでは選択した範囲の外を保ちます。呼び出し側で範囲全体を格納できる領域を用意してください。

非推奨の `"DPI"` で import した関数の packed 引数には `svBitPackedArrRef` または `svLogicPackedArrRef` を使います。呼び出し中に `svGetLogicVec32` や `svPutPartSelectLogic` など SV 3.1a の関数で読み書きできます。値全体の格納には `SV_CANONICAL_SIZE(width)` 語を用意します。同じ C 名には同じバージョン文字列を使ってください。タスクの import と各種 export には `"DPI-C"` を使います。

固定長の unpacked 配列は、たとえば `input int data[]` のような DPI-C の open array 仮引数に渡せます。C 側では `svOpenArrayHandle` を受け取り、`svLeft(data, 1)` と `svRight(data, 1)` で元の添字範囲を取得します。`svGetArrElemPtr1(data, i)` は 1 次元配列の要素を SV の添字で参照します。ハンドルの有効期間は呼び出し中です。

`context` を付けると、C 関数は `svGetScope()` で import の宣言スコープ、`svGetCallerInfo` で SV の呼び出し位置を取得できます。設計入力の後に `--run-args` を置くと、それ以降の引数は先頭の `-` や `+` も含めて実行中のプログラムに渡ります。

中断を伴わない import タスクには C の `int` 関数を用います。通常終了時は 0 を返します。有効な SV プロセスに対して非ゼロを返すと、呼び出し位置で fatal が発生して終了コード 1 になります。`context`、スカラー、packed 引数および固定長の open array は関数と同様に渡せます。

DPI-C の `export "DPI-C" function` は C リンケージ名を提供します。C の `context` import から現在のスコープの関数を呼べます。別のインスタンスの同名関数は `svSetScope` で選択します。スカラーの戻り値、`string` と `chandle`、スカラーと packed の入力・出力・入出力引数に対応します。C は出力用領域を用意し、packed ベクトルを下位側から32ビットずつ渡します。SV から通常復帰すると仮引数の宣言順に書き戻します。

C の `context` インポートタスクから、選択したスコープの `export "DPI-C" task` を呼べます。SV タスクが戻ると、出力を書き戻して C に整数 0 を返します。export したタスクは、遅延、イベント制御、`wait` で待つこともできます。その間、C のフレームはローカル変数を保ったまま中断し、ほかのプロセスが進みます。タスクが戻ると、呼び出したプロセスの中で C が再開します。これは macOS の arm64 と Linux の x86-64・arm64 で動きます。それ以外では、待つ必要のある呼び出しは実行時エラーです。インポート関数からの呼び出しは実行時エラーです。

中断中の C のインポートを囲む SV のコードが `disable` や `process::kill()` で終わると、export は C に 1 を返し、`svIsDisabledState()` は 1 を返します。C は資源を解放し、ほかの export を呼ばずに、インポートタスクから 1 を返さなければなりません。そうしないと、実行は致命的エラーで終わります。export したタスクそのものを disable したときは C に 0 が返り、C はそのまま続けられます。[IEEE 1800-2023 35.9、RUNTIME_ABI 9.6](spec/RUNTIME_ABI.ja.md)

新しい検証には [Accellera UVM 2020.3.2](COMPATIBILITY.ja.md) を使います。DPI-C 関数を使う場合は、DPI を有効にして UVM のソースをコンパイルし、実行時に `--uvm-dpi` を指定します。kirimasim は UVM の引数列挙、正規表現、HDL パスによる読み書き・force・release を提供します。外部の `-sv_lib` が同じシンボルを定義していれば、その定義を使います。

ソースと保存済み SIR のどちらでも実行時にライブラリを指定します。`-DKIRIMASIM_WITH_DPI=OFF` でビルドすると、スカラー import の構文解析と SIR の保存は利用でき、実際の呼び出しは診断されます。

## 言語と実行のリファレンス

実行にはSIRインタプリタと共有カーネルを使います。実行できるソースの形は、
フロントエンドが受理するSystemVerilogの一部です。記憶域、仮引数、ソースの形ごとの
正確な制限は[P1対応機能](P1_SUPPORT.ja.md)を参照してください。

### 値・式・集約値

- 整数値には符号付き・符号なし、64ビット超の幅を使えます。4値は0・1・X・Zを保持し、
  2値への変換ではX/Zのビットを0にします。
- 初期化していない対応済みの4値整数変数はX、2値変数は0、実数は0.0、文字列は空で始まります。
  通常の未駆動wire netはZに解決しますが、netの種類とほかのドライバの影響を受けます。
  対応するevent宣言は同期用のobjectを生成します。
- `real`・`shortreal`・`realtime`・文字列・enum・packed/unpacked構造体・packed union・
  固定多次元配列には実装済みの部分集合があります。
- 算術、論理、ビット、縮約、比較、シフト、条件、連結、キャスト、`inside`、代入パターン、
  選択の演算には、型の幅と状態の規則を適用します。case等価と通常の等価は別で、
  `case`・`casez`・`casex`・`case inside`も一致規則が異なります。
- 固定集約値のコピー・比較・ストリーミングは、対応する表現で使えます。
  ストリームには、動的な大きさの部分を含むものも含めて、どのビットストリーム型の値も入れられます。
  ストリーミングのスライス幅は定数が必要で、`with`、文字列の代入先、入れ子の
  ストリーミング代入先は未対応です。

演算ごとの規則は[値の意味論](spec/VALUE_SEMANTICS.ja.md)を参照してください。
仕様書内の未実装の表現に関する記載は、対応済みの宣言ではありません。

### 階層・手続き・スケジューリング

モジュール、パッケージ、対応済みのinterface/modport、generate、パラメータ、ソース内configは、
固定版のフロントエンドがエラボレーションします。パラメータ化やオブジェクトを
使う言語機能全体への対応を意味するものではありません。

実行する形には`initial`・`always`・`always_comb`・`always_latch`・`always_ff`・`final`、
名前付きprogram、static/automaticのtask/function、対応する`input`・`output`・`inout`・
`ref`・`const ref`引数があります。`final`は待機できません。分岐とループには対応範囲内の
`for`・`while`・`do`・`repeat`・`forever`・`foreach`・`break`・`continue`・`return`、
`unique`・`unique0`・`priority`・`randcase`・`randsequence`があります。

モジュールのプロセスはActive側、programのプロセスはReactive側の評価領域を使います。
遅延、イベント待機、ノンブロッキング代入、forkした処理は、それぞれのスケジューリングと
寿命の規則を保ちます。Observedでの報告やPostponedでの出力は、assertionや右辺を評価する
処理とは別です。ゼロ遅延制御はシミュレーション時刻を進めません。デザインの局所的な
時間単位と全体で最も細かい時間精度でスケジューリングと丸めを決め、`$timeformat`は
表示だけを変えます。

![開始時は q=0、d=1。q <= d で1を取り込んだ後に d=0 としても、Active の $display は q=0 を表示する。NBA で q が更新され、Postponed の $strobe は q=1 を表示する。](diagrams/nba-observation.ja.svg)

対応する並行処理には`fork`・`join`・`join_any`・`join_none`、`wait fork`、`disable fork`、
名前付きイベント、対応する名前付きblock/taskのdisableがあります。静的な整数記憶域を使う
クロッキングブロックでは、`@(cb)`、`#1step`・`#0`・`#d`のスキューを持つ入力、`#1step`・`#d`のスキューを持つ
出力とinout、代入内の`##n`を持つ変数とネットへの同期駆動を実装しています（SCHEDULER_SPEC
「承認済みのクロッキングブロック」）。文としての`##n`は、そのスコープの`default clocking`の
イベントを待ちます。仮想インタフェースを通した`@(v.cb)`、`v.cb.x`の読み出し、`v.cb.x`への駆動は、
ハンドルが持つインスタンスのブロックを使います（modport がブロックを名指す場合も同じです）。
静的な信号 1 個または packed 信号の固定範囲で、値変化、`posedge`、`negedge`、`edge` を待てます。
`clocking cb @(edge clk iff en);` なら、立ち上がりや立ち下がりの時点で `en` が真の場合だけ数えます。
その後 `en` だけが変わっても影響はありません。条件には同じインスタンスの整数変数やネット、定数、
固定選択を副作用のない演算子で組み合わせて使えます。

`clocking cb @(posedge clk iff en or negedge rst_n);` のように、イベントを `or` またはコンマでつなげます。
この例では `en` が偽でもリセットの立ち下がりを数えます。1 回の変化が複数の項に一致しても
1 サイクルだけ進みます。同じ時刻に別々の変化があれば 2 回進むことがあります。
入力のサンプルと保留中の駆動は全項で共有します。

入力には静的な packed 値を使う、副作用のない整数式を指定できます（14.5、14.13）。
`input choice = a.bus[b.index];` のように異なるインスタンスの信号を組み合わせることもできます。
たとえば `input #0 flag = bus[i];` はノンブロッキング代入を反映した後の Observed で
`bus` と `i` を両方読みます。`input flag = bus[i];` は既定の `#1step` で、どちらも
タイムスロット開始時点の値を使います。加算や `{bus[1], bus[3]}` のような連結にも対応します。
式の中での呼び出しと書き込みは対象外です。

クロックを含む変数の別のビットや、クロックのビット自体も出力として駆動できます。
クロックのビットが変化すると新たなイベントが起きることがあります。
出力の `#1step` は設計全体の時間精度で 1 ティックだけ更新を遅らせます。
宣言したモジュールの時間精度が 1 ps でも、別のインスタンスで 1 fs なら遅延は 1 fs です。
エッジ指定のスキューは未対応です。

クロッキングの input や inout に対するイベント制御は、ブロックが採ったサンプルを読みます。
`q <= @(negedge cb.bus[i]) d;` は発行時に `d` の値を取り、ビット `i` を選びます。
後で `i` が変わっても選んだビットは変わりません。発行元のタスクが復帰した後でも、
そのビットのサンプルが立ち下がると更新を予約します。繰り返し回数が 0 ならイベント制御を飛ばすので、
添字の式を評価しません（14.15）。

[名前付きforkのdisable](notes/named-fork-disable-execution.ja.md)は、親がscopeや呼び出しを抜けた後の子孫も対象にします。
[always_ffの式のイベント](notes/always-ff-expression-execution.ja.md)は整数の型付きwatchと任意のiffを使い、
ffのwriterと待機の制限を保ちます。最初の監視登録だけでは本体は実行しません。

即時・遅延即時アサーションに加え、モジュール、インタフェース、program の直下の `assert property`、
`assume property`、`cover property`、`cover sequence`、`restrict property` に対応しています。
クロックは静的な1ビット信号の立ち上がりで、プロパティの中、名前付きのプロパティの中、
`default clocking` のいずれかで与えます。`default disable iff` も使えます。
シーケンスでは遅延と範囲、繰り返し `[*]`、`[->]`、`[=]`、`and`、`or`、`intersect`、`within`、
`throughout`、`first_match` を、プロパティでは `not`、`and`、`or`、`implies`、`iff`、含意と
followed-by、`if`/`else`、`case`、`nexttime`、`always`、`eventually`、`until` の仲間、
`sync_accept_on`/`sync_reject_on` を、それぞれの強い形とともに使えます。名前付きのシーケンスと
プロパティは引数をとれます。プロパティの中の `$rose`、`$fell`、`$stable`、`$changed`、`$past(e, n)` は
クロックを明示しなければそのプロパティのクロックで、手続きでは推定したクロックで数えます。
開発版の履歴用クロックには、packed 信号全体または固定範囲の値変化、`posedge`、`negedge`、`edge` を指定できます。
値変化は範囲全体、エッジは範囲の最下位ビットを調べます。`or` またはコンマでつなぎ、各項に `iff` を付けられます。
`$past(d, 1, en, @(posedge a or negedge b))` の `en` は両方の項に適用します。
たとえば `$past(d, 2, enable, @(posedge clk iff ready))` は、立ち上がり時に
`enable` と `ready` がともに真だった時刻を 2 回さかのぼり、そのタイムスロットの
開始時に採った `d` の値を返します。条件には静的な packed 値を使った副作用のない整数式を
指定します。同じ時刻に複数のイベントがあっても、履歴に入るサンプルは最大 1 つです。

`$past(d, 1, en, @(cb))` は、クロッキングブロックが Observed で入力を公開した後に
`en` を調べます。そのため、元のエッジの後にノンブロッキング代入で更新した `en` が
判定に反映されることがあります。`d` はタイムスロットの開始時の値です。静的に決まる
ブロック名はリストの一項にでき、`always @(cb)` の手続きからも推定できます。

`always` や `always_ff` がイベント制御を 1 つだけ持ち、ほかにブロックするタイミング制御がない場合、
列のうち条件を満たすエッジが 1 つなら、そこからクロックを推定できます（16.14.6）。
たとえば `always_ff @(posedge clk or negedge rst_n) if (!rst_n) q <= 0; else q <= $past(d);`
では、本体で `rst_n` を調べるので、履歴を進めるのは `clk` の立ち上がりです。
イベントの記述順は問いません。手続きでクロックを一意に推定できなければ、
スコープ内の `default clocking` のイベントを使います。既定の指定もない場合はクロックを明示してください。

名前付きのシーケンスとプロパティは整数型のローカル変数を（初期値の有無を問わず）宣言でき、
`local input` の引数をとれます。一致の項目でそれに代入し（`(a, x = d)`、`n += d`、`n++`）、
void の関数、待たないタスク、システムタスクを呼べます。呼び出しは各終点で Reactive に実行します。
`triggered` と `matched` で同じクロックの名前付きのシーケンスの終点を読めます。output や `ref` の
ローカルの引数、複数のクロック、非同期の中断、再帰的なプロパティは診断します
（一覧は [ASSERTION_COVERAGE_SPEC](spec/ASSERTION_COVERAGE_SPEC.ja.md)）。オペランドは Preponed で採取し、
`disable iff` は現在値を読みます。アクションは Reactive で実行します。
`--stats=json` の `assertion.*` で評価回数、通常の成功、空虚な成功、失敗、無効化、未完了の件数を確認できます。
[スケジューラ](spec/SCHEDULER_SPEC.ja.md)と
[クロッキング入力の範囲](notes/clocking-input-1step-proposal.ja.md)を参照してください。

20.11 のアサーションの制御のタスク（`$assertcontrol`、`$asserton`、`$assertoff`、`$assertkill`、
6 つのアクションのタスク）で、アサーションと `unique`・`unique0`・`priority` の報告をオフ・オンにし、
保留中の試行をキルし、pass と fail のアクションを有効・無効にできます。アサーションの種類、指令の種類、
levels、スコープかアサーションのラベルのリストで選びます（[ASSERTION_COVERAGE_SPEC](spec/ASSERTION_COVERAGE_SPEC.ja.md)）。
無効な値の呼び出しは何もせず警告します。

### 動的コンテナ・クラス・ネット

クラスハンドルのコピーは同じオブジェクトを共有し、コンテナの値のコピーは独立した要素を作るため、[コピーのFAQ](FAQ.ja.md#are-copying-a-class-handle-and-copying-an-array-the-same-operation)で違いを確認してください。

対応済みの動的配列・キューには、生成、値の深いコピー、添字、参照、明示待機、対象となる
代入・NBA経路があります。キューのメソッドには`size`・`delete`・`insert`・`push_front`・
`push_back`・`pop_front`・`pop_back`、動的配列には`size`・`delete`があります。
対応する連想配列では添字による読み書き、`num`、`size`、`exists`、`delete` を使えます。走査・検索に使えるメソッドは後の一覧に種類別に記載します。
`{q, 1, a[0:1]}` のようなアンパック配列の連結は、要素と配列の全体をつなげます。代入先には、固定長配列、動的配列、キューを使えます。キューと動的配列は、固定長配列にも代入できます。実行時に要素の数が合わなければ、エラーを報告し、代入先を変えずに実行を続けます。このエラーは `--fail-on-error` の対象です。代入パターンは、代入の左辺、outputとinoutの引数、出力ポートの接続にも書けます。`'{a, b, c} = arr` は、`arr` の各要素を同じ位置の変数に入れます。要素は、受け取る値とビット数が同じビットストリーム型でなければなりません。
ビットストリーム型の間のキャストは、値のビットを並び順のまま区切り直します。`packet_t'(bytes)` はバイトの動的配列から構造体を作り、`bytes_t'(packet)` は元に戻します。構造体、配列、キュー、文字列は双方向にキャストでき、連想配列はキャスト元にできます。実行時にビット数が合わなければ、エラーを報告して実行を終えます。このような値の `$bits` は、その時点のビット数を返します。
配列、構造体、コンテナの全体は、オブジェクトの中や仮想インターフェースの先も含め、どこにあってもコピー、比較、引数、`?:` での選択に使えます。2 つの連想配列は、キーが同じで、対応する要素も等しいときに等しくなります。`byte` の配列に文字列リテラルを入れると、左端の要素から順に文字が入ります。残りの要素は 0 になり、入りきらない文字は捨てます。このような配列は `%s` で文字として表示でき、`$swrite` と `$sformat` の書き込み先にもなります。
条件を満たす静的な整数コンテナ全体を[暗黙の感度として監視](notes/implicit-container-execution.ja.md)できます。キューのスライスへの書き込み、一部の要素型や感度の形は未対応です。

static プロパティと static メソッドはオブジェクトを構築せずに使えます。特殊化ごとに、そのクラスで宣言した static プロパティをインスタンス間で共有します。
[クラスオブジェクト](notes/class-source-execution.ja.md)は段階的な構築、型付きフィールド、継承、直接・仮想メソッド、待機するタスク、浅いコピー、受け手の保持に対応します。
プロパティのビット、範囲、packed メンバーにブロッキング代入できます。`obj.pool[port]` のように固定配列の要素を選んでコンテナのメソッドを呼べます。
条件を満たす固定次元のないプロパティは、関数に `ref` または `const ref` で渡せます。プロパティへの NBA とイベント配列は未対応です。
手続きによる上書きは、上書き処理と呼び出し先がオブジェクトの状態に依存しなければ、オブジェクトと併用できます。[クラスプロパティの制限](P1_SUPPORT.ja.md#クラスのstaticプロパティと残るオブジェクトの境界)も参照してください。

[明示クロック本体](notes/class-clocked-execution.ja.md)では対応するobject操作を実行できますが、
トリガー・guard・watchの評価はobjectに依存しない範囲です。

通常の解決net、wired net、pull、駆動強度を扱い、ゲート、UDP、6種の方向付きMOSと
6種の受動スイッチは、記載した端子の形で実行できます。静的なinput/outputの部分ポートには
固定配列要素とそのbit/part/連結を含め、対象となる同種の4値ネットで物理的な強度を保持します
（[範囲](notes/array-element-port-execution.ja.md)）。`trireg` のネットは電荷を保ち、減衰し、スイッチを通して電荷を共有します。`alias` は、ネットの部分、連結、配列をビットごとにつなぎ、畳み込まない inout の接続も最下位ビットからビットごとにつなぎます。自分の遅延を持つネットは、遅れない値でそうしたネットワークに加わり、遅延した値を見るのはその読み手だけです
（[P6 M5](notes/p6-charge-storage-execution.ja.md)）。より広いport・alias・force、UDPの未接続ポート、
残るspecifyの形は、制限付きまたは未対応です。
[スカラーパス](notes/specify-execution.ja.md)と[単純な`if`・`ifnone`](notes/specify-state-execution.ja.md)は
共有スケジューラで実行します。条件付きのエッジ依存パス、それと並ぶ`ifnone`、`edge`キーワードも同じです（[P6 M1a](notes/p6-checks-off-execution.ja.md)）。
同じ入力と出力の無条件の単純パスと並ぶ`ifnone`はエラーです（IEEE 1800-2023 30.4.4.4）。GF180のセルモデルのように`===`や`!==`で書いたパス条件は表30-1の外で、
`-Wno-error=specify-condition-expr`で受け付けます。31.3と31.4の12のタイミングチェックが動き、違反ごとに報告します（[P6 M3](notes/p6-timing-checks-execution.ja.md)）。`--timing-checks=off`で止められます。遅延信号は元の信号の写しです（31.9.4）。`--negative-timing-checks=on` では、`$setuphold` と `$recrem` の負の制限値が遅延を与えます（31.9、[P6 M4](notes/p6-negative-limits-execution.ja.md)）。
あらゆる形のモジュールパスが動きます（[P6 M1](notes/p6-module-paths-execution.ja.md)）：ベクタと選択の端子、`inout`・インタフェースのポート・変数の終点、セルの中のあらゆるドライバ、2回宣言したパス。ネットに宣言した遅延（28.16）も動きます。
モジュールパスの出力でパルスの制御が動きます。`PATHPULSE$`、パルスの様式、`showcancelled`、上のオプションです（30.7、[P6 M2](notes/p6-pulse-control-execution.ja.md)）。`$sdf_annotate` は SDF ファイル（IEEE 1497-2001）を読み、モジュールパス、セル、負荷点の遅延とタイミングチェックの制限を設定します（[P6 M6](notes/p6-sdf-execution.ja.md)、SYSTEM_TASKS 16）。受動pathは残作業です。密な33入力UDPのプローブは[固定版slang `e81bcd25`](notes/slang-e81bcd25-update.ja.md)で通っています。

## システムタスク・関数・メソッド

以下は実装済みの名前の索引です。引数型と組み合わせには
[P1対応機能](P1_SUPPORT.ja.md#システムタスク関数メソッド)と
[システムタスク仕様](spec/SYSTEM_TASKS.ja.md)の制限があります。
仕様書に名前があるだけでは、ソースから対応済みとは判断できません。

### 出力・書式・報告

| 分類 | 名前・動作 |
| --- | --- |
| 即時のコンソール出力 | `$display`、`$write` |
| Postponedでの出力 | `$strobe`、`$monitor`、`$monitoron`、`$monitoroff` |
| ファイル出力 | `$fdisplay`、`$fwrite`、`$fstrobe`、`$fmonitor` |
| 文字列出力 | `$swrite`、`$sformat`、`$sformatf`、`$psprintf`（`$sformatf`の別名） |
| severity | `$fatal`、`$error`、`$warning`、`$info` |
| 実行制御 | `$finish`、`$stop`、`$exit`、`$stacktrace` |

display・write・strobe・monitor系は、ファイル向けと`$swrite`を含めて、末尾に`b`・`o`・`h`を
付ける形式にも対応します。`$strobe`・`$monitor`の引数はautomatic変数を読めません。
実行時の文字列やpacked値を使う書式式は、記載した形で使えます。

| 出力変換 | 用途 |
| --- | --- |
| `%b`、`%o`、`%h`・`%x`、`%d` | 整数の2進・8進・16進・10進 |
| `%c`、`%s` | 文字・文字列 |
| `%e`、`%f`、`%g` | 実数の書式 |
| `%t` | `$timeformat`で書式化した時刻 |
| `%m`、`%l` | 階層スコープ名とライブラリ・セル名 |
| `%p`、`%0p` | 対応する型付きの代入パターン。構造体は名前付き/位置形式 |
| `%v` | 捕捉した強度区間。net以外の整数式はStrongで表示 |
| `%u`、`%z` | 下位の語からネイティブのバイト順で出す32ビットの生データ。`%u`はX/Zを0にする |
| `%%` | パーセント記号そのもの |

幅と対応するフラグにはそれぞれの規則があります。実数の精度・フラグを、同じまま整数に
使えるという意味ではありません。バイナリのpacked出力先ではNULを保持し、文字列では
取り除きます。ソースの`%p`・`%0p`は[対応する型付きの値](notes/source-pattern-formatting.ja.md)を、
定数/実行時の書式と合法な遅延表示で扱います。[解決した強度の`%v`](notes/strength-format-execution.ja.md)は、
対応するnetの完全な強度区間を保ちます。残るpatternのハンドル/格納の形は未実装です。

失敗した箇所でシミュレーションを終了するには `$fatal` を使います。
`--fail-on-error` 指定時の `$error` は後続の検査と `final` を実行し、正常終了のコードを 1 にします。警告だけなら正常終了します。`$finish`・`$stop`の引数は報告レベルで、
OSの終了コードではありません。0は終了報告を抑止、1は既定、2はstderrへのカウンタJSONも
要求します。`$exit`は呼び出し元の起源にあるprogramの処理を終了し、program起源でなければ
無視します。

### ファイルとメモリの操作

| 分類 | 名前 |
| --- | --- |
| オープン・クローズ・フラッシュ | `$fopen`、`$fclose`、`$fflush` |
| 文字・文字列入力 | `$fgetc`、`$ungetc`、`$fgets` |
| 書式付き入力 | `$fscanf`、`$sscanf` |
| バイナリ入力 | `$fread` |
| 位置と状態 | `$ftell`、`$fseek`、`$rewind`、`$feof`、`$ferror` |
| メモリファイル | `$readmemb`、`$readmemh`、`$writememb`、`$writememh` |

ファイル記述子には、対応する標準入力・標準出力の形式もあります。相対ファイル名は
プロセスの作業ディレクトリが基準です。appendモードの出力はseek後もファイル末尾に書き、
seek可能なファイルでは書き込んだデータに位置を合わせます。メモリ操作は、記載した
固定整数メモリ、多次元の形、refの転送に対応します。動的メモリや未対応の集約値配置は
その範囲に含みません。

書式付き入力には、記載した整数・文字列・実数変換、幅、代入抑止、`%u`・`%z`のワード単位のバイナリ形式を
使えます。入力変換の`%t`・`%v`・`%m`は未実装です。`$fread`の整数代入先とメモリ代入先は、
個数、添字、書き戻しの規則が別です。部分読み取りや副作用を持つ代入先に依存する前に、
詳細なタスク仕様を確認してください。

### クエリ・数学・乱数

| 分類 | 名前 |
| --- | --- |
| 時刻 | `$time`、`$stime`、`$realtime`、`$timeunit`、`$timeprecision`、`$timeformat`、`$printtimescale` |
| 変換 | `$signed`、`$unsigned`、`$rtoi`、`$itor`、`$realtobits`、`$bitstoreal`、`$shortrealtobits`、`$bitstoshortreal` |
| 型と次元 | `$bits`、`$typename`、`$isunbounded`、`$dimensions`、`$unpacked_dimensions`、`$left`、`$right`、`$low`、`$high`、`$increment`、`$size` |
| ビットの性質 | `$countbits`、`$countones`、`$onehot`、`$onehot0`、`$isunknown` |
| 整数の数学 | `$clog2` |
| 実数の数学 | `$ln`、`$log10`、`$exp`、`$sqrt`、`$pow`、`$floor`、`$ceil`、`$sin`、`$cos`、`$tan`、`$asin`、`$acos`、`$atan`、`$atan2`、`$hypot`、`$sinh`、`$cosh`、`$tanh`、`$asinh`、`$acosh`、`$atanh` |
| 従来の乱数 | `$random`、`$dist_uniform`、`$dist_normal`、`$dist_exponential`、`$dist_poisson`、`$dist_chi_square`、`$dist_t`、`$dist_erlang` |
| プロセスごとの乱数 | `$urandom`、`$urandom_range`、`randcase`、`randsequence`、`shuffle`。CLIの既定シードは`--seed` |
| 実行時引数 | `$test$plusargs`、`$value$plusargs` |

クエリは対応する型・次元が対象です。実数と整数の変換の丸め、不定ビット、広い幅、乱数分布の
範囲には個別の規則があり、単なるキャストやホストライブラリの呼び出しとは扱いません。

### 組み込みメソッド

| 対象 | 実装済みのメソッドの部分集合 |
| --- | --- |
| 文字列 | `len`、`getc`、`putc`、`toupper`、`tolower`、`compare`、`icompare`、`substr`、`atoi`、`atohex`、`atooct`、`atobin`、`atoreal`、`itoa`、`hextoa`、`octtoa`、`bintoa`、`realtoa`、文字の添字 |
| enum | `first`、`last`、`num`、`name`、`next`、`prev` |
| 動的配列・キュー | 前述の生成・サイズ取得・変更の部分集合 |
| 対応する固定配列・動的配列・キュー・連想配列 | `sum`、`product`、`and`、`or`、`xor`、`min`、`max`、`map`と、対応する`with`式 |
| 対応する固定配列・動的配列・キュー・連想配列 | `find`、`find_index`、`find_first`、`find_first_index`、`find_last`、`find_last_index`、`unique`、`unique_index` |
| 対応する固定配列・動的配列・キュー | `reverse`、`shuffle`、`sort`、`rsort` |
| `with`句のイテレーター | `index`。要素のインデックス。宣言どおりのインデックス、位置、またはキー（7.12.4） |
| 対応する連想配列 | `num`、`size`、`exists`、`delete`、`first`、`last`、`next`、`prev` |
| 名前付きイベント | `.triggered`、記載したtrigger・waitの形、`wait_order`。イベント変数は、イベントへの参照か`null`を持つ。代入、`==`、`!=`、条件、引数、戻り値はその参照を使う |

対応するキーの整列は安定ですが、副作用を持つキーや、純粋性を確認できない関数を
すべて受理するものではありません。min/maxは元の要素を最大1個含む独立したキューを返し、
入力が空なら結果も空です。[配列メソッド](spec/VALUE_SEMANTICS.ja.md#79-実行時の配列メソッド2026-10-25承認)は連想配列をキーの順にたどります。値を返すメソッドは、呼び出しが始まった時点の配列を使います。`shuffle` は、`$urandom` と同じく、呼び出したプロセスの乱数生成器を使います。

## 波形のリファレンス

VCDの制御タスクは`$dumpfile`・`$dumpvars`・`$dumpoff`・`$dumpon`・`$dumpall`・
`$dumplimit`・`$dumpflush`です。`$dumpvars(0, scope)`はそのスコープと子孫を選択します。
CLIの`--wave`はファイルと初期選択を指定し、その場合はデザインの`$dumpfile`・`$dumpvars`を
警告付きで無視します。ほかの制御タスクは引き続き有効です。

対応する静的なnetと変数を4値で記録します。既定はタイムスロット境界で落ち着いた値を出し、
`--wave-glitches`は途中の遷移も記録します。途中で打ち切る実行やfinal手続きを含め、
終了時にファイルをフラッシュして閉じます。

unpacked配列、automatic変数、文字列やキューなどの動的データは省略します。
対象となるstaticのprogram/interface信号はVCDのmoduleスコープに出力します。FST は静的な対象選択・alias・時刻・制御を共有します。
全幅の4値と binary double の実数を保存し、glitch モードでは同一時刻の変化・event の発生を残します。
`$dumplimit` は圧縮 block 単位の緩い制限で、階層・block・終了処理で超過する場合があり、0で無制限にします。
`$dumpflush` は flush を要求し、close 後に読めるファイルになります。`--wave` がない場合はソースの名前が `.fst` でも
VCD のままです。viewer 互換性と性能は未確認です（[証拠](notes/fst-execution.ja.md)）。`$dumpports` は未実装です。
ダンプファイルを開けない場合は警告を出し、それだけでシミュレーションを失敗にはしないため、
ファイルが生成されたことも確認してください。出力の相対パスは作業ディレクトリが基準で、
既存ファイルはダンプ開始時に上書きします。[波形仕様](spec/WAVEFORM.ja.md)も参照してください。

## 出力・診断・統計

| 出力先 | 内容 |
| --- | --- |
| stdout | 標準出力向けのデザイン出力、`--dump-sir`のSIR、`--stats=json`の最終カウンタ行 |
| stderr | 通常実行の版・シード・引数の表示、診断、severityの報告、終了報告 |
| 指定したファイル | ファイルタスクの出力と波形 |

通常の位置付き診断は、ファイル・行・列を示します。未対応構文は原則として位置付きの
`error: unsupported:`と終了コード2で停止します。警告だけで終わった場合でも、
要求した出力がすべて生成されたと判断することはできません。

`--stats=json`は必要なら改行を挿入し、stdoutの最終行にJSON objectを1つ追加します。
その前にはデザインやSIRの出力が残るため、ストリーム全体がJSON文書になるわけではありません。
通常のカウンタは符号なしの回数で、`sim.end_reason`は文字列です。出るキーは実行モードで異なります。

| カウンタの分類 | 意味 |
| --- | --- |
| `front.*` | フロントエンドの処理と診断。そのモードで出るキーを確認 |
| `sir.*` | slot・process・block・命令など、変換後のデザインの大きさ |
| `sched.events.<region>`、`sched.time_slots` | 領域ごとの実行イベントとタイムスロット |
| `proc.*` | プロセスの生成・終了・起床・保持記録 |
| `slot.*`、`nba.*`、`wait.*`、`vm.instrs` | 値の更新、保留更新、購読、解釈した命令 |
| `sim.end_time`、`sim.end_reason` | 全体の時間精度のtickで表す終了時刻と終了理由 |

これらは処理回数であり、CPU時間・経過秒数・RSSではありません。比較するときはソースの版、
オプション、シードを保存してください。詳細は[性能仕様](spec/PERFORMANCE.ja.md)にあります。

## 終了と終了コード

| コード | 理由・意味 |
| --- | --- |
| `0` | `finish`・`quiescent`・通常の`stop`、確認モードの成功、`--max-time-ok`付きの`time_limit` |
| `1` | `fatal`、`--stop=error` 付きの `stop`、または `--fail-on-error` を指定し `$error` を報告した場合の正常終了 |
| `2` | 不正な入力・CLI、未対応ソース、設計の実行時エラー |
| `3` | 検証器の失敗など、コンパイラ・ランタイム内部の失敗 |
| `4` | `time_limit`・`wall_time_limit` |
| `5` | `zero_time_limit` |
| `6` | 呼び出し・スタック・子プロセス数の上限などの`resource_limit` |
| `130` | SIGINTによる中断 |

イベントキューが空になれば`quiescent`で終了します。対応する通常のシミュレーション終了経路は
`final`を実行し、`final`内では待機できません。コンパイル・入力の失敗や、プロセスの強制終了には
同じシミュレーションの後処理の保証はありません。

シミュレーション中の最初のSIGINTは、安全な地点での終了を要求し、2回目は直ちに
プロセスを終了します。コンパイル中はOSの通常のSIGINTの動作に従います。終了理由名と
OSの終了コードは別のインターフェースで、`--max-time-ok`はコードだけを変え、
`sim.end_reason`は変えません。

## 未実装のインターフェース

インターフェースは実行ファイルで利用可能になる前に仕様だけが承認される場合があり、仕様へのリンクを読むときは[文書の状態](FAQ.ja.md#document-states)を確認してください。

詳細な計画に記載されていたり、単体のslangで使えたりしても、以下はこの版のdriverが
受理する公開オプションではありません。

- 仕様にはあるが未完のもの：`--log`・`--diag-format=json`。
- 一覧にない `-U` などのフロントエンドの別名は有効にはしていません。
- コンパイル済みモデル向けの`build`・`run <model>`は、予定のインターフェースで、
  現在のサブコマンドではありません。

受動接続のモジュールパスと、[P5 終了の記録](notes/p5-exit.ja.md#left-for-later)が後回しにした形は未対応で、kirimasim は未対応として報告します。
cocotb 2.1.0 では、次のコマンドでクロック、リセット、同期コールバック、パラメータ、メモリ、force・release を Icarus 13.0 と照合できます。Icarus が対応する必要な機構は、
[P1の範囲](spec/P1_SCOPE.ja.md)に従って引き続きP1の対象であり、段階の分類で除外しません。
IEEE・Icarusの全機能との同等性は未確認です。[残る機能の一覧](P1_SUPPORT.ja.md#残っている作業と対象範囲)と
[完了条件の監査](history/P1_CRITERIA_GAPS_2026-10-28.ja.md)に日付付きの根拠があります。

cocotb 2.1.0 をインストールした Python と、Icarus 13.0 の `iverilog`、`vvp` を指定します。

```sh
python3 tools/run_cocotb_checks.py --kirimasim build/release/src/driver/kirimasim \
  --python .venv/bin/python --iverilog /path/to/iverilog --vvp /path/to/vvp --json cocotb.json
```

## 機能カバレッジ

covergroup の `sample()` で整数ビンと coverpoint の cross を集計できます。明示ビンがない整数の点は既定で最大 64 ビンに分け、列挙型には各列挙子のビンを作ります。`get_inst_coverage(n, total)` はインスタンスの達成率を返し、達成ビン数と定義ビン数を引数に書き込みます。既定の非マージ設定では `型名::get_coverage(n, total)` が全インスタンスの達成率を重み付き平均し、件数を合計します。

`type_option.merge_instances=1` を指定すると、同じ型の各インスタンスが同じビンに記録したヒット数を合計し、しきい値に達したビンを1件として数えます。たとえば、しきい値が2のビンに2つのインスタンスが1回ずつヒットすると、型の集計ではそのビンが達成済みになります。個別の達成率を取得するには `option.get_inst_coverage=1` を指定します。モジュール、インターフェース、クラス内の covergroup に対応し、`with function sample` の引数も渡せます。イベントでも採取でき、同じ時刻に何度起きても、そのたびにその瞬間の値を数えます。

整数の `wildcard bins` は、パターンの X・Z・? の位置で 0 または 1 に一致します。X・Z を含む標本はワイルドカードビンにヒットしません。`ignore_bins` と `illegal_bins` の値は通常ビンとクロスから除きます。採取中に禁止値が一致すると、その標本のカウンタを増やす前にビン名を報告し、終了コード 2 を返します。

ビンは、点のほかのビンが宣言しない既知の値を数える `default` やその配列にできます。値を `with` 節や集合の式（どちらも展開時に評価します）から取ること、採取時に `iff` の条件を読むこと、X・Z を含む値（同じビットとだけ一致します）を書くこともできます。遷移のビンは、`=>` でつないだ標本の列を数えます。`[*m:n]`・`[->m:n]`・`[=m:n]` の繰り返し、選択肢、遷移のビンの配列、遷移の `ignore_bins` と `illegal_bins`、`default sequence` を使えます。遷移は `stop()` をまたがず、点の `iff` が退けた標本では元のまま残ります。default のビンと `default sequence` は割合に入らず、カバレッジのファイルには `coverpoint-default-bin` の行として載ります。default と遷移のビンは 64 ビット以下の coverpoint を要します。coverpoint の型が持てないビンの値（符号なしの点での負の値、型が変えてしまう値、2 値の点での X・Z を含む値）は、「(19.5.7)」で終わる警告を出してビンに加わりません。範囲は型が持つ値だけを残し、端の `$` は型の最小か最大の値を表します。

クロスは任意の数の coverpoint や変数を取り、自分のビンを宣言できます。たとえば `bins b = binsof(cp) intersect {[0:3]} && binsof(cq.hi);` のように書き、`!`・`||`、点の値についての `with (式)` 節（`matches n` や `matches $` を付けられます）、値のタプルの定数のキューも使えます。クロスの `ignore_bins` はそのタプルをクロスのすべてのビンから除き、`illegal_bins` はさらに、標本がそれに当たると実行を止めます。クロスのどのビンも選ばないタプルはそれぞれ自動のビンを保ち、クロス自身のビンが先に並びます。kirimasim はこれらのビンをクロスを配置するときに求めるので、`with` 節とキューが読めるのは定数とコンストラクタの引数だけで、自分のビンを持つクロスのタプルは 1,048,576 個までです。

covergroup は、`covergroup cg @(posedge clk iff en or done);` のように任意のイベント制御で採取できます。式のエッジ、`iff`、`or`、名前付きイベント、クロッキングブロックを使えます。イベントが起きた瞬間に、それを起こしたプロセスが `sample()` を呼んだかのように採取します。covergroup は `covergroup cg(ref int v, input int lo);` のように `input` と `ref` の引数を取れます。coverpoint とガードはどの引数も読め、ビン、`with` 節、集合の式は実引数が定数の `input` の引数を読み、構築ごとに自分のビンを配置します。`start()` と `stop()` はグループだけでなく点やクロスにも使え、`set_inst_name()` はインスタンスに名前を付けます。19.7 のオプション（`weight`、`goal`、`at_least`、`comment`、`name`、`auto_bin_max`、`detect_overlap`、`cross_num_print_missing`、`cross_retain_auto_bins`、`per_instance`、`get_inst_coverage`）は `g.option.at_least = 2;` や `g.cp.option.weight = 0;` のようにインスタンスごとに読み書きでき、型のオプション `weight`、`goal`、`comment`、`merge_instances` は `cg::cp::type_option.weight` のように使えます。`detect_overlap = 1` は値を共有する値のビンを警告します。カバレッジのファイルは各インスタンスの現在の `at_least` と `weight` を記録し、`name`、`goal`、`comment`、`cross_num_print_missing` は既定値と異なるときに記録します。`type_option.strobe = 1`、`distribute_first = 1`、ブロックのイベント（`@@`）、ほかの covergroup を拡張する covergroup には対応していません。

`$get_coverage()` は、インスタンスを持つ covergroup 宣言全体のカバレッジを、その `type_option.weight` で重み付けして返します。`$set_coverage_db_name("file.json")` は、`--coverage` を与えないときにカバレッジのファイルに名前を付けます。最後に与えた名前が使われ、空の名前ではファイルを書きません。カバレッジのファイルは、並行の `cover property` と `cover sequence` の各文も配列 `directives` に記録し、試行の数と、成功と空成功の数、またはマッチの数を持ちます。`$load_coverage_db` には対応していません。

同じ設計の複数回の結果は `python3 tools/merge_coverage.py -o total.json run1.json run2.json` で合算します。同じビンのヒット数と同じ cover 文の数を足してから、各ビンのしきい値と coverpoint・cross の重みを使って達成率を計算します。[カバレッジ仕様](spec/ASSERTION_COVERAGE_SPEC.ja.md)

## コマンドの実行例

開発用ビルドの後、リポジトリのルートから実行します。添付の例の時間単位は1 ns、
時間精度は1 psです。準備の詳細は[ユーザーマニュアル](USER_MANUAL.ja.md)を参照してください。

### include・マクロ・ライブラリ・実行時引数

```sh
build/dev/src/driver/kirimasim --top=tb \
  -Idocs/examples/user_manual/include -DCOUNTER_WIDTH=8 \
  -y docs/examples/user_manual docs/examples/user_manual/tb.sv +cycles=6
```

先頭は`width=8 cycles=6`、サンプルは`t=20 ns q=1`から`t=70 ns q=6`までで、終了コードは0です。
`counter.sv`はライブラリパスから解決します。

### フロントエンドだけの検査

```sh
build/dev/src/driver/kirimasim parse --top=tb \
  -f docs/examples/user_manual/files.f
```

成功すれば終了コード0で、デザインの出力はありません。

### 検証済みSIRの出力

```sh
build/dev/src/driver/kirimasim --dump-sir --top=tb \
  -f docs/examples/user_manual/files.f > counter.sir
```

診断用のSIRダンプを生成し、再利用可能な実行ファイルを作るものではありません。

### 時刻上限と機械可読なカウンタ

```sh
build/dev/src/driver/kirimasim --max-time=25ns --max-time-ok --stats=json \
  --top=tb -f docs/examples/user_manual/files.f > bounded.out 2> bounded.log
```

終了コードは0です。最終JSON行の`sim.end_reason`は`time_limit`、`sim.end_time`は
`25000` tickです。その前のstdoutにはデザインのヘッダと20 nsのサンプルが残ります。

### スコープを絞った波形

```sh
build/dev/src/driver/kirimasim --wave=counter.vcd '--wave-scope=tb.dut' \
  --wave-glitches --top=tb -f docs/examples/user_manual/files.f
```

counterインスタンスの対象となる信号を選びます。ワイルドカードを使う場合は、
`'--wave-scope=tb.dut*'`のようにオプション全体を引用符で囲んでください。

## 根拠と関連文書

- [ユーザーマニュアル](USER_MANUAL.ja.md)：ビルド、順を追った実行例、トラブルシューティング。
- [P1対応機能](P1_SUPPORT.ja.md)と[P1機能例](P1_FEATURES.ja.md)：実装済みの形、制限、実行例。
- [CLI](spec/CLI.ja.md)、[値の意味論](spec/VALUE_SEMANTICS.ja.md)、
  [スケジューラ](spec/SCHEDULER_SPEC.ja.md)、[システムタスク](spec/SYSTEM_TASKS.ja.md)、
  [波形](spec/WAVEFORM.ja.md)、[性能](spec/PERFORMANCE.ja.md)：予定と明記した節も含む詳細な契約。
- [driver](../src/driver/main.cpp)：受理形式、既定値、終了コード。
  [共通入力のCLI検査](../tests/cli/run_common_input_tests.py)と
  [一般のCLI検査](../tests/cli/run_cli_tests.py)：独立した検証。

Issueには、正確な`--version`、コマンド、作業ディレクトリの構成、自分で書いた最小ソース、
期待結果と実際の結果、stderr、終了コードを添えてください。時刻や乱数に関係する場合は
timescaleとシードも記録します。リポジトリのIssueフォームを使い、非公開の設計、規格本文、
商用シミュレータの出力は含めないでください。
