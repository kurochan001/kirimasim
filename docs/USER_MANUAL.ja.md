# kirimasim ユーザーマニュアル

[English](USER_MANUAL.md) · 英語版と日本語版が食い違う場合は、英語版を正本とします。

kirimasimのビルド、SystemVerilogデザインのシミュレーション、波形の取得、
実行結果の確認方法を説明します。P3 の実行オプションは 2026-11-23 に `50c178cd` で確認しました。
counter、bit query、メモリ、強度、VCD/FSTの小規模な例を`kirimasim 0.0.0 (commit 9113955914d8)`で
確認しています。[統合記録](notes/main-integration-2026-11-04.ja.md)では、このコマンド確認と全CI、
日付付きの外部測定を区別します。再現に使うビルドの`--version`出力を保存してください。

オプション、システムタスクの分類、終了コードから調べる場合は、
[リファレンスマニュアル](REFERENCE_MANUAL.ja.md)を参照してください。
このユーザーマニュアルは、準備と順を追った実行手順を説明します。

既存シミュレータの実行手順を移す場合は[移行ガイド](PORTING.ja.md)を参照してください。
ほかの資料は[ドキュメント案内](README.ja.md)から目的別に探せます。

0.7.6 は既定で、静的アイランドを有効にした第1層の4状態 VM で実行します。`--tier=native`で対応するRTLを生成したC++で実行できます。実プロジェクトへの適用時は、使う構文の範囲を確認してください。[P1の対応一覧](P1_SUPPORT.ja.md)

## 目次

- [ビルドとバージョンの確認](#ビルドとバージョンの確認)
- [最初のシミュレーション](#最初のシミュレーション)
- [入力と実行モードの選択](#入力と実行モードの選択)
- [マクロと実行時引数の指定](#マクロと実行時引数の指定)
- [シミュレーション時刻の制御](#シミュレーション時刻の制御)
- [実行とリソースの上限](#実行とリソースの上限)
- [VCD波形の記録](#vcd波形の記録)
- [出力と統計の取得](#出力と統計の取得)
- [システムタスクとデータファイル](#システムタスクとデータファイル)
- [終了コードの読み方](#終了コードの読み方)
- [トラブルシューティング](#トラブルシューティング)
- [関連文書と問題の報告](#関連文書と問題の報告)

## ビルドとバージョンの確認

以下のコマンドは、LinuxまたはmacOSのPOSIXシェルで実行してください。必要なものは
次のとおりです。

- Gitと、初回のソースコード・依存ライブラリの取得に必要なネットワーク接続。
- CMake 3.28以上、Ninja、Python 3.12以上と、libffi のビルドに使う `make`。
- 対応するC++23コンパイラ。GCC 13以上、Clang 18以上とlibc++ 18以上の組、
  Clang 19以上とlibstdc++ 13以上の組、またはApple clang 17以上とXcode 26です。
  Clang 17・18とlibstdc++の組み合わせでは、固定バージョンのslangをC++23として
  ビルドできません。
- zlibとbzip2の開発用ヘッダ・ライブラリ。Debian/Ubuntuのパッケージ名は
  `zlib1g-dev`と`libbz2-dev`です。macOSではCommand Line ToolsのSDKを使います。

```sh
git clone https://github.com/kurochan001/kirimasim.git
cd kirimasim
cmake --preset release
cmake --build --preset release
ctest --preset release --parallel 4
export KIRIMASIM="$PWD/build/release/src/driver/kirimasim"
"$KIRIMASIM" --version
"$KIRIMASIM" --help
```

リリースは、同じ実行ファイルを `svdpi.h` とカウンタの例とともにアーカイブで添えます（D1）。
展開して `bin/kirimasim` を実行してください。VM にコンパイラは要らず、`--tier=native` には
`c++` という名前の C++20 コンパイラ（または `--cxx=` で与えるもの）が要ります。
`kirimasim lib-create` にはソースからのビルドが要ります。
0.7.2 以降のアーカイブには、[kirimasim-unr](https://github.com/kurochan001/kirimasim-unr) の対応表を作る
`bin/unr-targets` も入ります。測定に使うシミュレータと同じアーカイブのものを使ってください。

[アーカイブと SHA-256 一覧](https://github.com/kurochan001/kirimasim/releases/tag/v0.7.6)は一緒に取得してください。対象は glibc 2.38 以降の Linux x86-64 と macOS arm64（配布対象の下限 14.0）です。[検証環境](VALIDATION.ja.md#p7-checks)

チェックアウトがすでにある場合は、そのルートディレクトリで
`cmake --preset release`から実行してください。`KIRIMASIM`は、このマニュアルで使う
シェル変数です。kirimasimが設定として読み取る環境変数ではありません。実行ファイルを
絶対パスで保持するので、作業ディレクトリを変えても同じ変数で起動できます。

初回のCMake構成時に、バージョンを固定したslang、GoogleTest、スタンドアロンの
libfst、Z3、libffi 3.8.3（DPI-C 用）を取得します。Z3 を外す場合は `cmake --preset release -DKIRIMASIM_WITH_Z3=OFF` を、libffi を外す場合は `-DKIRIMASIM_WITH_DPI=OFF` を使います。
native FST 出力は、この固定版 libfst を使います。
ビルドの詳細は[FST依存設定](notes/fst-dependency-setup.ja.md)を参照してください。

通常の実行には`release`、デバッグには`dev`、サニタイザによる検査には`asan`・`ubsan`を
使えます。それぞれのビルド先は`build/<プリセット名>/`、実行ファイルは
`build/<プリセット名>/src/driver/kirimasim`です。別のプリセットを使う場合は、
そのプリセットでCMakeの構成とビルドを行い、`KIRIMASIM`を更新してください。
開発者向けの追加チェックは
[CONTRIBUTING](../CONTRIBUTING.ja.md)で説明しています。

以降の例は、リポジトリのルートを作業ディレクトリとして実行します。

### CI でリリースを使う

GitHub Actions のワークフローは、リリースのアーカイブを、同じタグにある setup
action で入れてから、`PATH` 上の `kirimasim` を実行できます。次の例では 0.7.6 に付属するカウンタを実行します。

```yaml
- id: kirimasim
  uses: kurochan001/kirimasim/setup@v0.7.6
  with:
    version: '0.7.6'
- run: |
    EXAMPLE="${{ steps.kirimasim.outputs.path }}/share/kirimasim/examples/user_manual"
    kirimasim --top=tb -I "$EXAMPLE/include" "$EXAMPLE/counter.sv" "$EXAMPLE/tb.sv"
```

`version` には `0.7.6` や `v0.7.6` のようなリリース、または既定の `latest` を
与えます。action が動くのは、`ubuntu-24.04` のような glibc 2.38 以降の Linux x86-64
のランナーと、macOS 14 以降の arm64 のランナーです。アーカイブは展開する前にリリースの SHA-256
の一覧と照合し、入れた版とアーカイブのディレクトリを出力 `version` と `path` で返します。
コンパイラは入れません。`--tier=native` にはランナー上の `c++` が要り、GitHub が用意する
ランナーにはあります。動かない参照にしたいときは、タグの代わりにタグが指すコミットを
書いてください。アーカイブは 0.6.2 からなので、それより前のリリースは
この方法では入れられません。

## 最初のシミュレーション

リポジトリには、次のファイルからなる実行例を用意しています。

- [counter.sv](examples/user_manual/counter.sv)：幅をパラメータで指定できるカウンタ。
  同期リセットを持ち、クロックの立ち上がりエッジでノンブロッキング代入を行います。
- [tb.sv](examples/user_manual/tb.sv)：周期10 nsのクロックを生成し、12 nsでリセットを
  デアサートするテストベンチ。サンプリング回数を指定できます。
- [settings.svh](examples/user_manual/include/settings.svh)：幅の既定値。
- [files.f](examples/user_manual/files.f)：インクルード先とソースファイルの一覧。

```sh
"$KIRIMASIM" --top=tb -f docs/examples/user_manual/files.f
```

テストベンチは、標準出力に次の結果を表示します。

```text
width=4 cycles=4
t=20 ns q=1
t=30 ns q=2
t=40 ns q=3
t=50 ns q=4
```

バージョン、乱数シード、終了理由などは標準エラー出力に表示されます。終了コードは0です。
テストベンチは、立ち上がりエッジでのノンブロッキング代入による更新が完了した後、
立ち下がりエッジで値をサンプリングして表示し、最後に`$finish`を呼びます。
明示的に終了しない限り、フリーランニングクロックがイベントをスケジュールし続けます。

サンプリング回数を増やす場合は、次のように実行します。

```sh
"$KIRIMASIM" --top=tb -f docs/examples/user_manual/files.f +cycles=6
```

最後の表示は`t=70 ns q=6`になります。サンプリング回数に0以下を指定すると、
サンプル内の`$fatal`により終了コード1で終了します。

## 入力と実行モードの選択

コマンドの書式は次のとおりです。

```text
kirimasim [options] <file>... [+plusarg]...
kirimasim parse [options] <file>...
kirimasim --version
kirimasim --help
```

通常のソース実行では、階層をエラボレーションし、SIR に変換してシミュレーションします。
`--dump-sir=1` で検証済み SIR を保存し、次回は `--load-sir` で読み込むとソースの読み直しを
省けます。native では、対応する部分のコンパイル済みモジュールもキャッシュに保存します。

どの段階まで確認したいかで、モードを選べます。

| 起動方法 | 最後に確認する段階 | シミュレーション | 主な結果 |
| --- | --- | --- | --- |
| `kirimasim parse ...` | フロントエンドの検査とエラボレーション | 実行しない | フロントエンドの診断 |
| `kirimasim --dump-sir ...` | SIRへの変換と検証 | 実行しない | 診断用SIRテキスト |
| `kirimasim --dump-sir=1 ...` | SIR への変換と検証 | 実行しない | 後から実行できる検証済み SIR |
| `kirimasim --load-sir=design.sir` | SIR の検証と実行 | 保存した設計を実行する | デザインの出力、指定した統計・波形 |
| `kirimasim ...` | 変換・検証・実行 | 実行する | デザインの出力、指定した統計・波形 |
| `kirimasim parse --vpi=... ...` | plugin登録、変換、reflection、`compiletf`の検査 | ソースは実行せず、pluginのコンパイル時処理は実行する | コンパイル時の診断 |

`--vpi`付きの`--dump-sir`もpluginのコンパイル時検査を行います。
[VPIの起動順序](notes/vpi-execution.ja.md#読込みと呼出し)に、コンパイル時の検査と実行時の呼出しの
境界を示します。構文解析の成功だけでは、デザインを実行できると判断できません。

ソース入力を使うモードは、それぞれの停止点までの段階を実行します。

```mermaid
flowchart LR
    inputs["ソースと<br/>--top、-I、-y、-D、-f"]
    fe["前処理、構文解析、<br/>型検査、エラボレーション"]
    feout["フロントエンドの診断（stderr）"]
    lower["SIRへの変換<br/>と検証"]
    sirout["SIRテキスト（stdout）"]
    exec["実行：VM または native C++<br/>共通カーネルを使用"]
    out["デザインの出力（stdout）、メッセージ（stderr）、<br/>波形、終了コード"]
    inputs --> fe
    fe -- "kirimasim parseはここで停止" --> feout
    fe --> lower
    lower -- "--dump-sirはここで停止" --> sirout
    lower --> exec
    exec --> out
```

### 構文解析とエラボレーションの確認

[エラボレーション](GLOSSARY.ja.md#elaboration)は、シミュレーション時刻を進める前にインスタンスを展開し、パラメータや型を確定する処理です。

入力オプションより前に`parse`を置きます。

```sh
"$KIRIMASIM" parse --top=tb -f docs/examples/user_manual/files.f
```

プリプロセス、構文解析、型チェック、エラボレーションを行い、シミュレーションは実行しません。
成功しても、SIRへの変換や実行が可能とは限りません。slangが受理する構文の中には、
kirimasimがまだ実装していないものがあります。

### 階層を調べる

カバレッジの範囲を選ぶ前に `inspect` でインスタンスのパスを調べられます。リポジトリ直下で実行します。

```sh
"$KIRIMASIM" inspect --top=tb -f docs/examples/user_manual/files.f \
  --depth=all --format=json
```

JSON に `tb` と `tb.dut` が現れます。カウンタだけを調べるには `--instance=tb.dut` を指定します。照会はエラボレーションで終わるため、成功しても実行できるとは限りません。`instanceLocation` と各ポートの `location` には、それが書かれているファイル、行、列が入ります。

`--schematic` を加えると、選択した各モジュールのグラフも出力します。どの代入、レジスタ、子インスタンスがどの信号を駆動するかが分かります。設計を SIR に変換するため、未対応の構文があると実行時と同じように失敗します。


### SIRへの変換と内容の確認

[SIR](GLOSSARY.ja.md#sir)はフロントエンドと実行の間で使う型付き命令と格納領域の表現で、位置づけは[処理の流れ](ARCHITECTURE.ja.md#処理の流れ)で確認できます。

```sh
"$KIRIMASIM" --dump-sir --top=tb -f docs/examples/user_manual/files.f > counter.txt
"$KIRIMASIM" --dump-sir=1 --top=tb -f docs/examples/user_manual/files.f > counter.sir
"$KIRIMASIM" --load-sir=counter.sir
"$KIRIMASIM" --tier=native --tier-check --load-sir=counter.sir
```

最初のコマンドは読みやすい診断形式 0 を出力します。2 番目は設計を変換して検証し、交換用の形式 1 で保存します。3 番目はそのファイルを検証し、ソースを読み直さずに VM で実行します。条件診断、初期値の変更、VPI を使う場合は、保存時にも対応するオプションを指定してください。[CLI 仕様](spec/CLI.ja.md)

4 番目のコマンドは保存した設計を `--tier-check` 付きで native で実行します。シェルの `>` で出力先を指定すると、保存に失敗した場合に空のファイルが残ることがあります。再利用の前に保存が成功したことを確認してください。

0.6.2 から[形式 1 の上限](REFERENCE_MANUAL.ja.md#saved-sir)がテキストとリストの記憶域でそれぞれ 256 MiB になりました。0.6.1 では順に 64 MiB と 128 MiB です。同じ設計で複数の試験を行う場合、保存は 1 回で済み、読み込み時に試験ごとに異なる plusargs を渡せます。[SPI の 5 試験](BENCHMARKS.ja.md#p7-spi-avip)に保存と再実行の所要時間を掲載しています。

<a id="native-workflow"></a>

### VM と native の使い分け

短い動作確認を1回だけ行うときや、RTL を変更しながら短いテストを繰り返すときは、既定の VM（`--tier=vm`）から始めると手軽です。1回のシミュレーションが長い場合や、多数のテストで同じ設計を使う場合は `--tier=native` を試してください。小さな回路でも数百万サイクル動かせば効果が出ることがあります。一方、大規模な設計でも、実行時間の大半を VM のプロセスが占める場合は短縮幅が小さくなります。[設計の種類ごとの効果](SPEEDUPS.ja.md#どんな設計が速くなるか)

native は初回に対応する RTL をコンパイルし、モジュールをキャッシュに保存します。2回目以降は条件が一致するモジュールを再利用します。生成コードやコンパイラが変わると再コンパイルが必要になることがあります。`--cache-dir=<ディレクトリ>` で保存先を選べます。省略時は `XDG_CACHE_HOME` に値があれば `$XDG_CACHE_HOME/kirimasim`、それ以外は `$HOME/.cache/kirimasim` を使います。

![同じ条件で3回実行したときの比較。VMは毎回実行し、nativeは初回にコンパイルして、残り2回はモジュールを再利用する。](diagrams/native-cache-runs.ja.svg)

手元の設計で判断するには、Release ビルドを使い、入力・サイクル数・波形出力の設定をそろえます。次の例では各コマンドの経過時間（`real`）を比べます。新しいディレクトリを指定するので、native の初回はコンパイルを含み、2回目はキャッシュを再利用します。

```sh
cache=$(mktemp -d)
time "$KIRIMASIM" --tier=vm bench/comb_chain.sv +n=250000
time "$KIRIMASIM" --tier=native --cache-dir="$cache" bench/comb_chain.sv +n=250000
time "$KIRIMASIM" --tier=native --cache-dir="$cache" bench/comb_chain.sv +n=250000
```

3回とも同じ結果が出ることを確認してください。単発の実行なら VM と native 初回の時間を比べます。同じモジュールでテストを繰り返すなら、native 初回の時間に、残りの回数分のキャッシュ再利用時の時間を足して比較します。測定を数回繰り返すと判断しやすくなります。短縮が小さい場合は、時間計測とは別の native 実行に `--report-tier=tiers.jsonl` を加えると、プロセスごとの `native_calls` と `vm_instructions` を確認できます。

### C++ を生成・コンパイルして読む

`--tier=native` を1回指定すると、対応する RTL の C++ を生成し、モジュールの
コンパイルと読み込みを経てシミュレーションまで実行します。`--cache-dir` に
ディレクトリを指定すると、生成した `model.cpp` とコンパイル済みモジュールを保存できます。

```sh
mkdir -p build/native-example
"$KIRIMASIM" --tier=native --cache-dir=build/native-example/cache \
  --report-tier=build/native-example/tiers.jsonl bench/comb_chain.sv +n=32
find build/native-example/cache -name model.cpp -print
```

`find` が表示したファイルを開くと生成 C++ を読めます。`tiers.jsonl` でプロセスの
`native_calls` が正なら、実際に生成コードが呼ばれています。島の所属を調べるには
`--report-islands`、生成コードの効果を VM と照合するには `--tier-check` を使います。
[実行オプション](REFERENCE_MANUAL.ja.md#p3-の実行オプション)

<a id="read-the-tier-report"></a>

### ティアのレポートを読む

`--report-tier=<file>` は、実行後にプロセスごとの 1 行を JSON で書き出します。どのプロセスが生成コードで動き、残りがなぜ VM に残ったかを調べられます。

```sh
"$KIRIMASIM" --tier=native --report-tier=tiers.jsonl \
  docs/examples/islands/levels.sv
```

| 項目 | 意味 | 見方 |
| --- | --- | --- |
| `native_calls` | そのプロセス専用の生成関数で評価した回数 | 多いほど生成コードで動いています。アイランドの中では、通常の経路を通った回数です。 |
| `fused_evals` | [レベル関数](ARCHITECTURE.ja.md#static-islands)、または融合した領域の中で評価した回数 | 最も速い経路です。 |
| `vm_entries`、`vm_instructions` | VM に入った回数と、そこで実行した SIR 命令の数 | `vm_instructions` の大きい順に並べると、ネイティブ実行の速さを抑えているプロセスが分かります。 |
| `rejection`、`exclusions` | 生成コードがない理由、アイランドに入らない理由 | 該当する構文を [P1 の対応範囲](P1_SUPPORT.ja.md)で調べます。 |
| `check_native_calls` | `--tier-check` で比較のために呼んだ回数 | 通常の実行には含まれません。 |

この例では、組み合わせ回路の 4 つのプロセスの `fused_evals` が、それぞれ 1,000 になります。`initial` は代入の間で待つので、`native_calls` に数えます。VM での実行が多いプロセスは、次のように並べられます。

```sh
python3 -c "import json; rows=[json.loads(x) for x in open('tiers.jsonl')]
for r in sorted(rows, key=lambda r: -r['vm_instructions'])[:10]: print(r['vm_instructions'], r['name'], r['rejection'])"
```

<a id="code-coverage"></a>

### コードカバレッジを測る

```sh
"$KIRIMASIM" --top=tb -f docs/examples/user_manual/files.f \
  --tier=native --sim-threads=2 --coverage=coverage.json \
  --code-coverage=line,branch,toggle --coverage-scope=tb
```

カウンタは `t=50 ns q=4` で終了します。`coverage.json` の `code` に `tb` とその子孫の測定値が入ります。機能カバレッジだけを測るには `--coverage` だけを指定します。計測対象を含む設計を再実行するときは、`--dump-sir=1` と `--load-sir` でコードカバレッジの種類と範囲の起点をそろえ、出力先とスレッド数は実行時に指定します。

種類に `expression` を加えると、2 項以上の論理式を項ごとに計測します。たとえば `ready && valid` で `ready` が偽なら、`false@0` と、評価を省いた `valid` の `skipped@1` が増えます。`ready` が真で `valid` が偽なら、増えるのは `true-masked@0` と `false@1` です。評価しても真偽が不明な項は `unknown` に項番号を付けて数えます。ファイルの定義は `code-3` になり、定数の項は `unmeasured` に並びます。この計数から MC/DC の達成は判定できません。

種類に `fsm` を加えると、FSM として認識したレジスタの状態と遷移を数えます。候補は、クロックなどのエッジで更新するレジスタのうち、列挙型のものや `case` で値を調べるものです。各タイムスロットの処理が完了した時点で値を読み取ります。たとえば `0, 0, 1` の順に観測し、0 から 1 への遷移が計測対象なら、`state@0`、`state@1`、`arc@0-1` が各 1 回増えます。X や Z を含む値は `state@unknown` に数え、その前後をまたぐ遷移は数えません。`fsm` を指定したファイルの定義は `code-4` です。候補を除外した理由は `unmeasured` で確認できます。たとえば `partial` はレジスタの一部への書き込みを表します。詳しくは [FSM の認識規則](spec/ASSERTION_COVERAGE_SPEC.md#fsm-points-p12-m5)をご覧ください。

状態機械は、IEEE 1800-2023 40.4 のコメントで指定することもできます。`state_vector` コメントのあるモジュールでは、コメントで指定した状態機械だけを測ります。状態は、同じ列挙の名前を付けたパラメータです。

```systemverilog
parameter [1:0] /* tool enum link */ IDLE = 0, SEND = 1, WAIT = 2;
logic [1:0] /* tool enum link */ state, next;
/* tool state_vector state */
```

一部のビット（`state_vector ctrl[3:2] link_state enum link`）や連結（`state_vector {busy, phase} link_state enum link`）も指定できます。詳しくは[状態機械のプラグマ](spec/ASSERTION_COVERAGE_SPEC.ja.md#状態機械のプラグマ2026-12-25-承認)をご覧ください。

種類に `assertion` を加えると、アサーションごとに起きたことを数えます。行は `attempt`、`success`、`vacuous`、`failure`、`disabled`、`killed` の 6 つです。たとえば `assert property (@(posedge clk) req |-> ack)` では、クロックエッジごとに `attempt` が 1 回増え、`req` が 0 なら `vacuous`、1 なら `success` か `failure` が増えます。`vacuous` だけで `success` がないアサーションは、まだ何も確かめていません。`assertion` を指定したファイルの定義は `code-5` です。

テストベンチは、実行中に計数を読み、十分になったところで止まれます（IEEE 1800-2023 の 40.3）。次のループは、`dut` 以下の文の 95% が実行されるまでテストを続けます。

```systemverilog
do run_one_test();
while ($coverage_get(`SV_COV_STATEMENT, `SV_COV_HIER, dut) * 100
       < 95 * $coverage_get_max(`SV_COV_STATEMENT, `SV_COV_HIER, dut));
```

| 関数 | すること | 必要な種類 |
| --- | --- | --- |
| `$coverage_control` | インスタンス、モジュール、階層のカバレッジを、開始、停止、リセット、確認する | `` `SV_COV_STATEMENT `` は `line`、`` `SV_COV_TOGGLE `` は `toggle`、`` `SV_COV_FSM_STATE `` は `fsm`、`` `SV_COV_ASSERTION `` は `assertion` |
| `$coverage_get_max`、`$coverage_get` | 対象の数と、カバー済みの対象の数を返す | 同上 |
| `$coverage_save`、`$coverage_merge` | 1 種類の計数を `<name>.kirimacov` に書く。前の実行の計数を足す | 同上 |

`--code-coverage` がないとき、これらの関数は `` `SV_COV_NOCOV ``（0）を返し、上のループは 1 つのテストで終わります。カバレッジがあるかは `` $coverage_control(`SV_COV_CHECK, …) `` で確かめられます。これらの関数を呼ぶ設計では、`--coverage=<file>` を省けます。詳しくは[カバレッジ関数](spec/ASSERTION_COVERAGE_SPEC.ja.md#カバレッジ関数ieee-1800-2023-4032026-12-25-承認)をご覧ください。

C のアプリケーションは、同じ計数を VPI で読み、制御できます（40.5）。対象は、ブロックの中の文、信号のビット、状態機械の状態、アサーションの結果です。プロパティの一覧は [VPI_SPEC の「カバレッジ」](spec/VPI_SPEC.ja.md#カバレッジ)にあります。

行に `"source":[2,17,5]` とあれば、ファイルの先頭にある `sources[2]` が示すソースの 17 行目、先頭から 5 バイト目を指します。名前は作業ディレクトリからの相対パスです。`--coverage-root=<dir>` で起点を変えられます。範囲外のファイル名は空文字列になります。保存した SIR の相対パスを正しく解決するには、保存時と同じ作業ディレクトリで読み込みます。マージ後に表が残るのは、すべての入力に同じ名前が同じ順で並んでいるときだけです。

スレッド数の上限が 2 のとき、シミュレーションを進めるスレッドに加えてワーカーを 1 つ使えます。小さな設計では 1 スレッドだけで動くこともあります。[実行オプション](REFERENCE_MANUAL.ja.md#p3-の実行オプション)

<a id="merge-coverage"></a>

### 複数回の実行のカバレッジを併合する

同じ設計とカバレッジ設定で実行します。例えば `--seed=11` と `--seed=17` の結果を
`--coverage` でそれぞれ `seed-11.json` と `seed-17.json` に保存します。
配布アーカイブを展開したディレクトリで、Python 3.12 以降を使って次のように実行します。

```sh
python3 share/kirimasim/tools/merge_coverage.py -o merged.json seed-11.json seed-17.json
```

ソースツリーでは `tools/merge_coverage.py` にあります。対応する測定点の回数を足し合わせ、
互換性のないファイルの併合はエラーにします。

<a id="vpi-plugin"></a>


### C pluginのVPIを使う

```sh
"$KIRIMASIM" --vpi=./plugin.vpi design.sv
```

`--vpi=<file>`は繰返し可能で、明示したパスを指定順に読みます。
[最初の対応範囲とpluginのビルド](notes/vpi-execution.ja.md)を参照してください。
このオプション付きの`parse`・`--dump-sir`は、SIRの変換とcompiletfまで実行し、calltfや
シミュレーションcallbackは呼びません。0.5.0 からは、cocotb が使うオブジェクト、値、遅延モード、
コールバックにも VPI が対応し、`-sv_lib` で DPI-C のライブラリを読み込めます。
[リファレンスマニュアル](REFERENCE_MANUAL.ja.md)、[VPI_SPEC](spec/VPI_SPEC.ja.md)、
[P5 終了の記録](notes/p5-exit.ja.md#left-for-later)の後回しにした形を参照してください。

プラグインのビルド時に VPI の版を指定しなかった場合は、たとえば `--vpi-default=1364v2001` で IEEE 1364-2001 の互換モードを選べます。省略時は IEEE 1800-2023 です。ビルド時に版を指定したプラグインは、同時に読み込んでもその版で動作します。[指定できる版](spec/CLI.ja.md)を参照してください。

### VPI プラグインから配列を読む

`vpi_get_value_array` は、静的な変数の配列やネットの配列から、複数の要素を 1 回の呼び出しで読みます。`vpi_put_value_array` は、複数の要素を 1 回で書き換えます。次のプラグインは、`int bank[2:1][0:2]` の要素を 4 つ読み、1 つを書き換えます。

```sh
cc -std=c11 -fPIC -shared -undefined dynamic_lookup -I"$KIRIMASIM_INCLUDE" \
  docs/examples/vpi/read_array.c -o read_array.vpi
"$KIRIMASIM" --vpi=./read_array.vpi docs/examples/vpi/read_array.sv
```

`KIRIMASIM_INCLUDE` には `vpi_user.h` のあるディレクトリを指定します。ソースツリーでは `src/kernel/include` です。配布アーカイブにはこのヘッダーが入っていません。Linux では `-undefined dynamic_lookup` を外してください。実行結果は次のとおりです。

```text
21 22 10 11
bank[1][0] is now 99
```

[![bank[2][1] から 4 つ読むと、bank[2][1]、bank[2][2]、bank[1][0]、bank[1][1] の順に返ります。](diagrams/vpi-array-order.ja.svg)](diagrams/vpi-array-order.ja.svg)

| 手順 | プラグインでの書き方 |
| --- | --- |
| 要素の形式を選ぶ | `values.format = vpiIntVal` |
| 最初の要素を指定する | unpacked 次元ごとに 1 つの添字を、左から順に並べる |
| 読む | `vpi_get_value_array(bank, &values, start, 4)` |
| エラーを調べる | `vpi_chk_error(0)` が 0 を返せば成功 |
| 次の配列の読み取りより前に値を使う | バッファは kirimasim のもの。`vpiUserAllocFlag` を付けると自分のバッファを渡せる |

ネットの配列に書くと、要素ごとの置き値（deposit）になります。`vpiPropagateOff` は使えません。[ソース](examples/vpi/)・[VPI 仕様](spec/VPI_SPEC.ja.md)

### 最近の実行範囲を試す

[P1の機能例](P1_FEATURES.ja.md)にはclassと仮想メソッド、名前付きforkのdisable、
always_ffの式のイベント、固定配列要素のポートの例があります。各例の制限も確認してください。
[明示クロック本体のclass操作](notes/class-clocked-execution.ja.md)と
[単純な条件付きスカラーspecify](notes/specify-state-execution.ja.md)も、文書化した範囲で実行できます。
classが実行できても波形や全property対象に対応するとは限らず、静的な要素ポートと任意の部分inoutも別です。
よくある組み合わせは[FAQ](FAQ.ja.md)で説明します。

### トップ階層の指定

`--top=tb`と`--top tb`は、エラボレーション対象のトップ階層を選択します。
複数のトップを指定する場合は、オプションを繰り返します。指定しなければ、
入力ソースにトップのコンフィギュレーション（config）が
1つだけある場合はそれを選びます（ほかのconfigが`use ...:config`で使うconfigは
トップのconfigではありません）。複数あれば、明示的な選択が必要です。
`--top=tb`は、design文で`tb`を名指すトップのconfigがあれば、それを使います。
configがなければ、ほかのモジュールからインスタンス化されていないモジュールを
slangがトップモジュールに選択します。

configを明示的に選ぶ場合は、`--top=cfg:config`と指定できます。同名のモジュールが
ある場合もこの書式を使います。configの選択やソースライブラリのバインディングには追加の制約が
あります。[CLI仕様](spec/CLI.ja.md)を参照してください。

### ファイルリストとインクルードパス

添付の`files.f`の内容は次のとおりです。

```text
+incdir+docs/examples/user_manual/include
docs/examples/user_manual/counter.sv
docs/examples/user_manual/tb.sv
```

`-f <ファイル>`で、ファイルに書いたフロントエンド向けの引数を読み込みます。
ファイルリスト内の相対パスは、リストファイルの配置先ではなく、プロセスの作業
ディレクトリを基準に解釈されます。kirimasimの実行オプションと実行時のプラス引数は、コマンドラインに
指定してください。

同じ入力は、直接指定することもできます。

```sh
"$KIRIMASIM" --top=tb -Idocs/examples/user_manual/include \
  docs/examples/user_manual/counter.sv docs/examples/user_manual/tb.sv
```

`-I<dir>`・`-I <dir>`でインクルードパスを追加できます。`files.f`内の既存形式
`+incdir+<dir>`も同じ用途に使えます。混在した複数のパスも指定順を保ちます。それらより
先に作業ディレクトリを、後にincludeを書くファイル自身のディレクトリを探索します。空白を含むパスは`-I "include dir"`のように
引用符で囲んでください。共通形式の`-I`・`-D`・`-y`は`dd2c0188`から使えます。
古いビルドでは`--version`と`--help`を確認してください。

### ライブラリモジュールの探索

ライブラリモジュールには`-y<dir>`・`-y <dir>`・`--libdir=<dir>`を使います。
slangのライブラリ解決と、設定した`+libext+<拡張子>`で未解決の定義を探索します。
これらはインクルードパスを追加せず、`-I`もライブラリパスは追加しません。

`counter.sv`を直接列挙する代わりに、ライブラリから探索できます。

```sh
"$KIRIMASIM" --top=tb -Idocs/examples/user_manual/include \
  -DCOUNTER_WIDTH=8 -y docs/examples/user_manual \
  docs/examples/user_manual/tb.sv +cycles=6
```

明示するソースは`tb.sv`だけです。未解決の`counter`インスタンスに対して、ライブラリの
`counter.sv`を読み込みます。`width=8 cycles=6`を表示し、最後は`t=70 ns q=6`になります。
ライブラリ指定は`-ydocs/examples/user_manual`または`--libdir=docs/examples/user_manual`と
書くこともできます。これらの入力形式は`parse`でも使えます。

### ファイルをライブラリに分ける

ライブラリマップのファイル（IEEE 1800-2023 33.3）は、ファイルを名前の付いたライブラリに分けます。RTL とゲートの
モデルのように、同じ名前のモジュールを 2 つ持つ設計を扱えます。`lib.map` の例です。

```systemverilog
library rtlLib rtl/*.sv;
library gateLib gate/*.sv;
```

```sh
kirimasim --libmap=lib.map tb.sv              # rtlLib が先、次に gateLib
kirimasim --libmap=lib.map -L gateLib tb.sv   # gateLib が先
```

マップがファイルを読むので、並べるのは `tb.sv` だけです。インスタンスごとにライブラリを選ぶには config を使います
（`instance tb.dut.alu liblist gateLib;`、33.4.1.3）。`%l` は、インスタンスのライブラリとモジュールを表示します。
パス、順序、最上位の規則は[コマンドラインの仕様](spec/CLI.ja.md)にあります。

言語規格はIEEE 1800-2023に固定されており、切り替えるオプションはありません。
kirimasimのコマンドラインが受け付けるフロントエンドのオプションは限られており、
単体のslangの全オプションを使えるわけではありません。フロントエンドの警告には、
`-W<name>`・`-Wno-<name>`・`-Werror[=<name>]`を指定順で渡せます。
実行時エラーや資源上限を無効にはしません。`--compat=default|vcs|all`も固定版の
フロントエンドのプロファイルを選び、省略時は厳格な設定です。include探索とwriterの境界を含む
[モードの違い](REFERENCE_MANUAL.ja.md#フロントエンドの互換モード)を参照してください。
別の製品と実行結果が同等だという主張ではありません。
仕様にあるエラボレーション上限4種は直接指定できます。

```sh
build/dev/src/driver/kirimasim parse --max-hierarchy-depth=64 --max-generate-steps=10000 design.sv
build/dev/src/driver/kirimasim --max-constexpr-depth=64 --max-constexpr-steps=100000 design.sv
```

`--dump-sir`にも適用し、既定値・数値の構文・診断はslangに任せます。上限による拒否は
シミュレーション前のコンパイルエラー（終了2）です。0でも無制限にはなりません。
重複指定の扱いと極端な階層上限値の観測は、[フロントエンドの上限](REFERENCE_MANUAL.ja.md#フロントエンドのエラボレーション上限)を参照してください。

## マクロと実行時引数の指定

`-DNAME`・`-DNAME=value`・`-D NAME`・`-D NAME=value`で前処理マクロを定義します。
既存の`+define+NAME`・`+define+NAME=value`形式も使えます。値に空白、引用符、
ワイルドカードがある場合は、シェルに渡す引数全体を引用符で囲んでください。

値の省略時は`1`、`-DNAME=`のように空の値を明示した場合は空に展開します。
値に含む`+`や2個目以降の`=`も保ちます。固定版フロントエンドは、両形式を混ぜた場合も
同名マクロの最初の事前定義を保持します。他のシミュレータと共有するコマンドでは、
`-DNAME=1`のように値を明記してください。値なしの`-DNAME`の既定値はツールで異なります。

```sh
"$KIRIMASIM" --top=tb -DCOUNTER_WIDTH=8 \
  -f docs/examples/user_manual/files.f +cycles=6
```

サンプルの表示の先頭は`width=8 cycles=6`になります。ヘッダは、`COUNTER_WIDTH`が
未定義の場合だけ既定値を定義します。

同じマクロを既存のプラス形式で指定することもできます。

```sh
"$KIRIMASIM" --top=tb '+define+COUNTER_WIDTH=8' \
  -f docs/examples/user_manual/files.f +cycles=6
```

`+`で始まるほかの引数は、フロントエンド用に予約した`+incdir+`、`+define+`、
`+libext+`を除いて実行時のプラス引数（plusargs）になります。設計内で`$test$plusargs`や
`$value$plusargs`を使って読みます。サンプルでは、次のように使っています。

```systemverilog
if (!$value$plusargs("cycles=%d", cycles)) cycles = 4;
```

プラス引数はコマンドラインの順序で渡されます。マクロの定義やモジュールの
パラメータの上書きにはなりません。設計側で読み取り、使う必要があります。

`--seed=<n>`は、`$urandom`、`$urandom_range`、`randcase`で使う既定の乱数シードを
指定します。既定値は0で、引数は符号なし64ビットの10進整数です。設計内で明示するシードや、
従来の`$random`系には別の規則があります。[システムタスク仕様](spec/SYSTEM_TASKS.ja.md)を
参照してください。

```sh
"$KIRIMASIM" --seed=42 --top=tb -f docs/examples/user_manual/files.f
```

このカウンタの例は乱数を使わないので、表示する値は変わりません。

### 最上位モジュールのパラメータの上書き

`-G<名前>=<値>` または `-G <名前>=<値>` を使うと、ソースを変えずに、最上位モジュールのパラメータを別の値にできます。

```sh
"$KIRIMASIM" inspect --top=counter -GWIDTH=16 docs/examples/user_manual/counter.sv
```

`parameter WIDTH = 16` と表示されます。シミュレーション、`parse`、`lib-create`、`--dump-sir` でも同じように使えます。

- 値は、`16`、`4'b1x0z`、`1.25`、`pkg::FAST` のような定数式です。文字列には引用符も渡すので、シェルでは `-GNAME='"fast"'` と書きます。
- その名前のパラメータを持つ、すべての最上位モジュールの値が変わります。その下のインスタンスは変わりません。
- どの最上位モジュールにもない名前はエラーです。`localparam`、型パラメータ、`top.u.W` のような階層名、同じ名前の繰り返しもエラーです。

## シミュレーション時刻の制御

シミュレーション時刻は設計内の時刻、実時間はコンピュータ上で待つ時間であり、上限の使い分けは[時刻の用語説明](GLOSSARY.ja.md#simulation-wall-time)を参照してください。

設計内で`timeunit`と`timeprecision`、または`` `timescale``を指定します。
`--timescale=<単位>/<精度>`は、独自のtimescaleを持たない設計要素の既定値で、
指定しなければ`1ns/1ns`です。サンプルは単位`1ns`、精度`1ps`を明示しています。
`$timeformat`は時刻の表示を変えるもので、スケジューリングの精度は変えません。

```sh
"$KIRIMASIM" --timescale=1ns/1ps --top=tb -f docs/examples/user_manual/files.f
```

`--mintypmax=min|typ|max`は、遅延式などの`min:typ:max`で使う式を選びます。
既定値は`typ`です。

### シミュレーション時刻で終了する

```sh
"$KIRIMASIM" --max-time=25ns --top=tb -f docs/examples/user_manual/files.f
```

設計は先頭行と20 nsの値を表示し、理由`time_limit`、終了コード4で終了します。
上限によって終了する場合は、境界の時刻までの全イベントを処理し、`final`を実行します。
それより前に設計が終了するか、イベントが尽きれば、上限より早く終了することもあります。

値は、0以上の10進数の直後に`s`、`ms`、`us`、`ns`、`ps`、`fs`のどれかを付けます。
例えば`10us`や`1.5ns`です。設計の時間精度へ最も近い値に丸め、ちょうど半分は0から
遠い側へ丸めます。

このシミュレーション時刻の上限で終了したときに終了コード0を返すには、
`--max-time-ok`を追加します。

```sh
"$KIRIMASIM" --max-time=25ns --max-time-ok --top=tb \
  -f docs/examples/user_manual/files.f
```

### 実時間によるタイムアウト

`--max-wall-time=<秒数>`は、コンパイルを除いたシミュレーション実行の実時間を
制限します。整数秒で指定し、既定値の0は無制限です。到達すると、理由
`wall_time_limit`、終了コード4になります。`--max-time-ok`を付けても変わりません。

シミュレーションのセーフポイントで確認するため、ブロック中のホスト側処理を
強制的に中断するものではありません。`final`プロシージャには実時間の上限を
適用せず、完了まで実行します。

## 実行とリソースの上限

実行の上限によって、長いシミュレーションと時刻の進まないループを切り分けられます。
回数は符号なしの10進整数で指定します。

- `--max-zero-delay=<n>`：1つのタイムスロットで、イベントをActiveまたはReactiveへ
  移動する回数。既定値は**1,000,000**です。
- `--max-slot-events=<n>`：1つのタイムスロットで、全リージョンを通して実行するイベント数。
  既定値は**100,000,000**です。上記のリージョンへの移動を伴わず、プロセス同士が
  互いに起床させ続ける場合も検出します。
- `--max-steps=<n>`：1つのプロセスが、待機せず連続して実行する第1層の命令数。
  既定値は**1,000,000,000**です。遅延やイベント待ちを含まないループを検出します。
- `--max-procs=<n>`：実行時に作った、まだ終了していない子プロセスの数。
  既定値は**1,000,000**です。エラボレーションで生成した静的プロセスと、終了後も
  保持している記録は含めません。
- `--max-call-depth=<n>`：1つのプロセスで入れ子になったタスク・関数呼び出しの深さ。
  既定値は**10,000**です。実行時には、シミュレーション用スレッドのスタック残量も
  検査します。

先頭の3種類は終了コード5、プロセス数・呼び出し深さ・スタックの上限は終了コード6で
終了します。回数の上限は0で無効にできますが、`--max-call-depth`だけは正の値が必要です。
`--max-scc-iter=<n>` は、両方の実行層でアイランド内の帰還が収束するまでの反復回数を制限します。既定は 65,536 回です。上限に達すると `kirima-comb-not-converged` を報告し、終了コード 5 で停止します。

例えば、開発中に小さめの上限で実行するには、次のように指定します。

```sh
"$KIRIMASIM" --max-steps=1000000 --max-slot-events=100000 \
  --max-procs=10000 --max-call-depth=1000 --top=tb \
  -f docs/examples/user_manual/files.f
```

通常は既定値で十分です。上限に達した場合は、値を増やす前に、表示された上限と回数、
問題を再現する設計を調べてください。`--max-steps`の診断にはプロセス名も含まれます。

### 停止の方針と範囲外アクセスの警告

- `--stop=finish`：`$stop`でシミュレーションを終了し、終了コード0を返します。既定値です。
- `--stop=ignore`：`$stop`から戻り、呼び出したプロセスを続けます。
- `--stop=error`：`$stop`で終了コード1を返します。終了理由は`stop`のままです。
- `--stop=suspend`：`$stop`でシミュレーションを一時停止します。標準入力の`continue`の行で同じ
  シミュレーション時刻から続け、`finish`の行で終わります。コマンドは端末からもファイルからも
  与えられます。例：`kirimasim --stop=suspend tb.sv < commands`
- `--bounds-check=warn`：実行時の不正なpacked選択や固定長配列の添字を、ソース位置ごとに
  1回警告し、終了時にアクセス回数を表示します。既定値は`--bounds-check=off`です。
  警告を有効にしても、アクセス結果の値は変わらず、それだけで実行失敗にもなりません。

```sh
"$KIRIMASIM" --bounds-check=warn --stop=error --top=tb \
  -f docs/examples/user_manual/files.f
```

この範囲検査は、あらゆるコンテナ操作を検査するものではありません。検査する形と例は
[P1の機能例](P1_FEATURES.ja.md)で説明しています。

### 除去されたパルスを報告する

`--report-pulses`は連続代入・ゲート・UDP・遅延付き強度／スイッチモデルで、
慣性遅延が取り消した変化を報告します。取消しごとに、ソース位置と正確な時刻を
標準エラーへ注記します。値・イベントのスケジューリング・標準出力・カウンタは
保ちます。既定はoffで、同じ位置の繰り返し取消しも毎回報告します。同じ保留値、
transport NBA、シミュレーション終了はパルス注記を出しません。
[実行例](P1_FEATURES.ja.md#除去されたパルスの報告)も参照してください。

## VCD波形の記録

波形は実行中に選択した信号を記録するため、信号や遷移が見えないときは[選択と記録の制限](FAQ.ja.md#why-is-a-signal-or-transition-missing-from-vcd)を確認してください。

```sh
"$KIRIMASIM" --wave=counter.vcd --top=tb -f docs/examples/user_manual/files.f
"$KIRIMASIM" --wave=counter-dut.vcd '--wave-scope=tb.dut' \
  --top=tb -f docs/examples/user_manual/files.f
```

出力したVCDは、VCDを読める波形ビューアで開いてください。出力先のパスは作業
ディレクトリを基準とします。同名のファイルがある場合は、ダンプ開始時に上書きします。

`--wave-scope=<パターン>[,<パターン>...]`で、スコープとその子孫を選びます。
パターンはスコープの階層パス名に照合し、`*`は任意の文字列、`?`は1文字に一致します。
親スコープが一致した場合も、その子孫を選びます。シェルによる展開を避けるため、
パターンを引用符で囲んでください。

```sh
"$KIRIMASIM" --wave=counter-filtered.vcd '--wave-scope=tb.dut*' \
  --top=tb -f docs/examples/user_manual/files.f
```

既定では、各タイムスロットの終了時点の値を記録します。`--wave-glitches`を
付けると、スロット途中の変化も記録します。

コマンドラインの`--wave`の代わりに、次のブロックをサンプルの`tb`モジュールへ追加して
実行することもできます。

```systemverilog
initial begin
  $dumpfile("counter-from-design.vcd");
  $dumpvars(0, tb);
end
```

`$dumpvars(0, tb)`は、指定スコープとその下位階層をすべてダンプ対象にします。制御用の`$dumpoff`、
`$dumpon`、`$dumpall`、`$dumplimit`、`$dumpflush`も使えます。`--wave`を指定すると、
ファイル名と記録対象はコマンドラインが決めるので、設計側の`$dumpfile`と`$dumpvars`は
警告して無視します。ほかの制御タスクは引き続き働きます。`--wave`がなくても、
`--wave-scope`と`--wave-glitches`は、設計側が開始したダンプに適用されます。

現在のVCD出力は、対応する静的なネット・変数・スコープを記録します。
unpacked配列、automatic変数、文字列やキューなどの動的データは記録しません。
対象となるstatic信号について、program・interfaceもVCDのmoduleスコープとして出力します。`--wave=counter.fst` で native FST を選び、対象選択と制御を共有できます。
`--wave` がない場合は、ソースの `$dumpfile` の末尾を `.fst` にしても VCD のままです。
FST は実数を native double とし、`$dumplimit` は圧縮 block 単位の緩い制限なので最終サイズが指定値を超える場合があります。
`$dumpflush` は flush を要求し、close で読めるファイルとして完成します。viewer 互換性・性能は未確認です。
[実行の証拠](notes/fst-execution.ja.md)を参照してください。
`$dumpports` は、モジュールのインスタンスのポートを、強度と、駆動している側とともに、拡張 VCD のファイルに書き出します。
ファイルを開けない場合は警告してシミュレーションを続けるため、ファイルが作られたかも
確認してください。詳細は[波形仕様](spec/WAVEFORM.ja.md)にあります。

## 出力と統計の取得

通常のシミュレーションでは、出力を2つのストリームに分けます。

- **標準出力**：`$display`、`$write`、`$strobe`、`$monitor`など、標準出力を宛先にした
  設計の出力。
- **標準エラー出力**：kirimasimのバージョン・シード・引数の行、診断、`$error`・`$warning`などの報告、
  終了メッセージ。

設計の出力を比較する場合は、分けて保存します。

```sh
"$KIRIMASIM" --top=tb -f docs/examples/user_manual/files.f \
  > design.out 2> diagnostics.log
```

`--autoflush`は、display・write・strobe・monitor系タスクの実行ごとに標準出力を
フラッシュします。標準出力を宛先にしたファイル出力タスクも対象です。パイプの相手や
対話的な読み手が、実行途中の出力をすぐに受け取る必要がある場合に使います。

```sh
"$KIRIMASIM" --autoflush --top=tb -f docs/examples/user_manual/files.f
```

画面で確認しながら出力をファイルにも残すには、新しいファイル名を指定します。

```sh
"$KIRIMASIM" --logfile=sim.log --top=tb -f docs/examples/user_manual/files.f
```

ログに入るのは標準出力だけです。既存のファイルは上書きせずエラーにするので、先に古いログを消すか、別の名前を指定してください。

### 回数カウンタの取得

```sh
"$KIRIMASIM" --stats=json --top=tb -f docs/examples/user_manual/files.f \
  > stats.out 2> diagnostics.log
tail -n 1 stats.out
```

`--stats=json`は、標準出力の最後の行にJSONオブジェクトを1つ追加します。
前には設計の出力があるので、ファイル全体がJSON文書になるわけではありません。
主なキーは`sim.end_reason`、`sim.end_time`、`sched.time_slots`、`sched.events.active`、
`nba.scheduled`、`vm.instrs`です。`sim.end_time`の単位は設計全体の時間精度のtickで、
必ずしもナノ秒ではありません。これらは処理の回数で、実時間やメモリ使用量ではありません。

`parse`や`--dump-sir`でもカウンタを出せます。その場合は、そのモードの処理を表し、
シミュレーションの統計ではありません。[性能カウンタ仕様](spec/PERFORMANCE.ja.md)を
参照してください。

## システムタスクとデータファイル

表示・書式化、ファイル入出力、メモリファイルの読み込み、時刻・型の照会、乱数、
実行制御などのタスクを実装しています。対応する形と引数の型は
[P1対応機能](P1_SUPPORT.ja.md)にあります。ソースの`%p`・`%0p`は
[記載した型付きの値](notes/source-pattern-formatting.ja.md)に対応します。
[実行例](P1_FEATURES.ja.md#assignment-pattern-formatting)も参照してください。
[解決した強度の`%v`](notes/strength-format-execution.ja.md)は、対応するnetの完全な強度区間を保ちます。net以外の整数はStrongで表示します。

メモリファイルを使う簡単な例として、作業ディレクトリに`memory_demo.sv`を作成します。

```systemverilog
module memory_demo;
  logic [7:0] memory [0:3];
  initial begin
    $readmemh("memory.hex", memory);
    $display("first=%h last=%h", memory[0], memory[3]);
  end
endmodule
```

同じディレクトリに`memory.hex`を作ります。

```text
10 20 ab ff
```

```sh
"$KIRIMASIM" --top=memory_demo memory_demo.sv
```

出力は`first=10 last=ff`です。将来のイベントがないので、理由`quiescent`で正常終了します。
クロックが動き続けるテストベンチでは、通常は`$finish`で明示的に終了させます。

`$readmemh`、`$fopen`、`$dumpfile`などに渡す相対ファイル名の基準は、プロセスの作業
ディレクトリです。ファイルタスクでは、記述子や戻り値も確認してください。
固定長配列、動的配列、キューは使える操作が異なります。コードを移す場合は、
[コンテナの例](P1_FEATURES.ja.md#動的配列とキュー)も参照してください。

## 終了コードの読み方

シミュレータの正常終了だけでは設計の自己検証の合格は保証されないため、テストスクリプトを書くときは[終了コード0のFAQ](FAQ.ja.md#does-exit-0-prove-my-self-check-passed)も確認してください。

ビルドやテストのスクリプトでは、実行ファイルの終了ステータスを取得してください。

- **0**：通常の`$finish`、イベントが尽きた場合の`quiescent`、既定の`$stop`。
  `--max-time-ok`付きのシミュレーション時刻の上限でも0です。
- **1**：`$fatal`、`--stop=error` 指定時の `$stop`、または `--fail-on-error` 指定時に `$error` を報告し、それ以外は正常に終了した実行。
- **2**：不正なコマンドラインや入力、未対応の構文、実行時の設計の誤り。
- **3**：SIR検証器の失敗など、kirimasimの内部エラー。
- **4**：シミュレーション時刻または実時間の上限。シミュレーション時刻には、上記の
  例外があります。
- **5**：時刻が進まない実行の上限。
- **6**：実行時プロセス数、呼び出し深さ、シミュレーション用スタックのリソース上限。
- **130**：SIGINT。通常はCtrl-Cです。

自動実行を確実に失敗させたい自己検査には、例えば
`if (actual !== expected) $fatal(1, "mismatch");`のように`$fatal`を使います。
複数の失敗をまとめて確認するには、各箇所で `$error` を呼び、次のように実行します。

```sh
kirimasim --result=result.json --fail-on-error tb.sv
```

テストベンチは `final` まで続きます。エラーが1件以上あれば、正常終了のコードは 1 になります。
JSON には最初のエラー、重大度別の件数、シミュレーションの終了理由が記録されます。
複数の箇所で起きたエラーは `error_places` で確認できます。箇所ごとに最初のメッセージ、
初回の時刻と報告件数が分かります。同じモジュールでもインスタンスが違えば別に集計します。
100 か所に達した後も、その 100 か所の集計は続きます。それ以外の箇所からの報告の延べ件数は
`error_reports_omitted` に入ります。
出力先のディレクトリは実行前に作成してください。

`$finish`と`$stop`の数値引数は報告の詳しさであり、OSの終了コードでは
ありません。`$finish(2)`は統計の表示も要求します。

シミュレーション中の最初のCtrl-Cは、安全な検査点での停止と`final`の実行を要求します。
2回目は直ちにプロセスを終了させます。コンパイル中のSIGINTは、OSの通常の動作に従います。

## トラブルシューティング

段階ごとの最小化、SIRの確認、診断の実行例は[不具合調査ガイド](DEBUGGING.ja.md)、
再実行する範囲とテスト結果の読み方は[検証・再現ガイド](VALIDATION.ja.md)を参照してください。

### ヘッダやデータファイルが見つからない

作業ディレクトリと、`-f`の中のパスを確認してください。インクルード先は
`-I<dir>`・`-I <dir>`・`+incdir+<dir>`で追加します。インクルードの検索先を指定しても、実行時のファイルタスクが
データを探す場所は変わりません。

### モジュールが見つからない

ソースを直接列挙するか、`-y <dir>`・`--libdir=<dir>`を使い、モジュール`counter`に対する
`counter.sv`のように名前が一致するファイルを置いてください。別の拡張子が必要なら
`+libext+<拡張子>`を指定します。`-I`のディレクトリはincludeの探索先であり、ライブラリの
ディレクトリはヘッダを探しません。[ライブラリの実行例](#ライブラリモジュールの探索)を参照してください。

### parseは成功するが実行が終了コード2になる

`parse`が動かすのはslangのフロントエンドまでです。`--dump-sir`で変換を確認し、
最初の位置付き診断を調べてください。合法なSystemVerilogの形でも、kirimasimでは
未対応の場合があります。再現例を小さくし、[P1対応機能](P1_SUPPORT.ja.md)で、その構文や
記憶域の型の制限を確認してください。

### 信号がXやZになる

kirimasimは4値を保持します。初期値のない通常の4値整数変数はXで始まります。
駆動のない通常のwireネットは、ほかのドライバやネット種別が値を決めなければZになります。
リセットとドライバを確認し、`%b`や`%h`で値を表示してください。
`--init-values=zero`・`one`・`random`は、初期値のない4値整数変数と新規メモリ要素の
既定値を変えます。明示初期値、ネット、2値変数、不正な読み出しの既定値は保ちます。
`random`は`--seed`を使い、設計の`$random`・`$urandom`の系列を消費しません。
X以外を選ぶと版の行の次に注記を出します。既定へ戻す指定は`--init-values=x`です。
[実行例](P1_FEATURES.ja.md#ソース変数の初期値)も参照してください。

`--cond-x=warn`は、`if`・`?:`の条件と`case`の選択式に含むX/Zを検出します。
ソース位置ごとに1回警告し、最後にX/Zを検出した評価回数を出します。既知の1により真となる
`2'b1x`も対象ですが、値や分岐結果は変えません。既定は`--cond-x=off`です。
`--cond-x=error`は設計の実行時エラーとして終了し、`final`を実行します。
`final`内の診断は既存の終了方針に従い、`final`開始前の終了理由を保ちます。

### 終わらない、または上限に達する

待機のないループ、`#0`の繰り返し、互いを起こすプロセス、終了条件のないクロックを
調べてください。終了コード5では、表示された上限と回数を確認します。
`--max-steps`の診断にはプロセス名も含まれます。
終了コード6では、再帰や実行時のfork生成を確認します。調査中は、上記の時刻・リソースの
オプションで実行を制限できます。

### 波形に信号や変化が出ない

ダンプファイルの警告、スコープのパターン、信号の記憶域・型、現在のVCDの制限を
確認してください。同じタイムスロットの途中の変化は、`--wave-glitches`で記録できます。
シミュレーションの終了コードが0でも、ファイルを開けたとは限りません。

### 仕様書にあるオプションが拒否される

仕様書は予定の動作も含みます。`--log` と `--diag-format=json` は今後の予定です。
ログの保存には、シェルのリダイレクトを使ってください。`--help`は短い一覧で、この
マニュアルの各節ではフロントエンド向けのプラス形式も含めて、現在使える指定を説明しています。

<a id="always-star-order"></a>

### 0.7.1 の後で `always @*` の結果が変わった

0.7.2 からは、`always @*` も `always_comb` と同じように、静的アイランドの中で依存の順に実行します。落ち着いた後の値は同じですが、途中の動きが変わることがあります。

| 見えるもの | 0.7.1 | 0.7.2 | 確かめ方 |
| --- | --- | --- | --- |
| [comb_order.sv](examples/islands/comb_order.sv) で `a` が立ち上がったときの `y` の変化 | 2 回 | 0 回 | `--disable-pass=islands` を付けると 2 回に戻る |
| `--state=2` で `a` と `b` が 0 のままのときの `always @* y = !(a & b)` | `y=0` | `y=1` | 既定の 4 値では、`y` は以前のまま |

1 つ目の例では、`second` が `a` に追いつく前に `y = a ^ second` を実行するか、後に実行するかが違います。標準はどちらの順序も認めているので、テストベンチでこのようなパルスを数えないでください。クロックエッジや `$strobe` のように、信号が落ち着いてから値を読みます。4 値で実行して `--disable-pass=islands` の有無で結果が変わるなら、その結果は評価の順序に依存しています。

### ほかのシミュレータと結果が違う

両シミュレータのバージョン、入力ファイル、オプション、乱数シード、標準出力、標準エラー出力、終了コードを
記録します。比較前に、競合、初期化、時間精度、未対応の形を確認してください。
ネット、スイッチなどに残る制限は、[P1対応機能](P1_SUPPORT.ja.md)にあります。
IEEEの全面的な準拠や、Icarusとの完全な機能同等性は確認できていません。

## 関連文書と問題の報告

[リファレンスマニュアル](REFERENCE_MANUAL.ja.md)に、実装済みCLI、既定値、
タスクの索引、実行の終了結果をまとめています。

2026-10-29の追加対応では、既定または明示した`#1step`と`@(cb)`を使う入力専用の
クロッキングブロック、および駆動強度を保持する静的なinput/outputの部分ポートを扱います。
正確な対応範囲は[P1対応機能](P1_SUPPORT.ja.md)を参照してください。より広い部分ポートの形は未対応です。
この追加対応は、本書冒頭の基準コミットより後の変更です。P5.4 で、`#0` と `#d` のスキュー、出力、inout、
同期駆動、`default clocking` を使う `##n` のサイクル遅延、仮想インタフェースを通したクロッキングブロックを
加えました（[リファレンスマニュアル](REFERENCE_MANUAL.ja.md)を参照）。

- [P1対応機能](P1_SUPPORT.ja.md)：実装済みの形と残る制限。
- [P1の機能例](P1_FEATURES.ja.md)：追加の言語機能の実行例。
- [CLI仕様](spec/CLI.ja.md)、[システムタスク仕様](spec/SYSTEM_TASKS.ja.md)、
  [波形仕様](spec/WAVEFORM.ja.md)：詳細な契約。予定の作業を説明する節では、実装状況も
  確認してください。
- [P1完了報告](notes/p1-m8-report.ja.md)と[10月28日時点の完了条件の監査](history/P1_CRITERIA_GAPS_2026-10-28.ja.md)。
- [CONTRIBUTING](../CONTRIBUTING.ja.md)：Issueのフォームと参加の決まり。

問題はリポジトリのIssueフォームから報告してください。自分で書いた最小の再現例、
正確なコマンドと作業ディレクトリの構成、`--version`、期待結果と実際の結果、終了コードを
添えます。時刻や乱数に関する問題では、timescaleと乱数シードも添えてください。
非公開の設計や規格本文のコピーは含めず、自分の言葉で説明し、分かる場合は規格の節番号を
示します。現在、リポジトリはPRではなく、Issueと仕様の提案を受け付けています。
