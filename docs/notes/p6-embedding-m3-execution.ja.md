# 埋め込み M3：実装の記録

[English](p6-embedding-m3-execution.md) · 英語版が正本です。この日本語版は英語版に従い、両者が異なるときは英語版が優先します。

日付：2026-12-07。このノートは、[埋め込みの計画](p6-embedding-plan.ja.md)の[承認済みの M3 の提案](p6-embedding-m3-proposal.ja.md)の実装を、段階ごとに記録します（提案 3）。

## 動くもの

| 段階 | コミット | 動くもの |
| --- | --- | --- |
| 1. Verilator での行列 | このノートのコミット | `embed/wrapper_matrix_verilator` が、Verilator を host として M2 の行列を動かします。38 行で、それぞれ macOS の Verilator 5.054 で、Verilator の直接の実行と同じです（2026-12-07） |
| 2. Linux | — | 保守者の Linux の機械で（2026-12-07、Verilator 5.054）：埋め込みの 32 の試験が通る。`embed/wrapper_matrix_verilator` の 38 行と `embed/wave_matrix` の 72 ファイルを含む |
| 3. CI | `verilator-install.yml` を足すコミットと、`ci.yml` を変えるコミット | ワークフロー `Verilator install time` は、macOS のランナーで Homebrew から Verilator 5.054 を 7 秒で入れた（run 47711806857、2026-12-07）。2026-12-07 の保守者の包括的な承認により、CI の macOS の dev のジョブがそれを入れ、push のたびに Verilator をホストにして埋め込みの試験が動く。Linux のランナーには十分新しいものがない |

## 段階 1：Verilator での行列

### 動かすもの

`tests/embed/run_wrapper_matrix.py --host=verilator` は、それぞれのテストベンチ H を Verilator 5.054 で、設計のソースとともに 1 回、中の方式ごとの W と共有ライブラリとともに 1 回ずつ作り、両方のプログラムを動かします。設計、テストベンチ、ライブラリは M2 の行列のものです。両方の状態のモードの 4 つのクロックの形、終わり、パラメーターです。行は、次の 4 つの条件を満たすときに通ります：

- H と M が出す行は、順も含めて、終了コードとともに直接の実行のものです。
- 終わりについての Verilator 自身の行（`$finish`、`$stop`、`%Fatal`、`Aborting`）は、同じ種類が同じ順で来ます（その文は W の位置を名指します。M14）。
- M の中の `$fatal` の後に、M のメッセージと W のものの両方があります。
- パラメーターについては、上書きのないときとは違うパラメーターを直接の実行がトップに見せる上書きだけを、W がそのメッセージとともに失敗する build で拒みます。

パラメーターの規則は kirimasim でも同じで、そこでは M2 の表とも一致しなければなりません。設計は、値の隣に N の幅と符号も出すようになりました。

### 読み方

- **Verilator の build。** Verilator 5.054 は `--binary --timing --build-jobs 1 -Wno-lint -Wno-style` で動き、ライブラリを `-LDFLAGS "<ライブラリ> -Wl,-rpath,<そのディレクトリ>"` でリンクします。lint と style 以外の警告は致命的なままなので、W のパラメーターの検査（`USERFATAL`）は build を止めます。Verilator は `-Mdir` の親を作らないので、ランナーが作ります。
- **2 値の host での 4 値のライブラリ。** 4 値のライブラリの行も等しくなります。Verilator は `x` と `z` の入力に自身の値を与え、M は両方の実行で同じ値を見ます。
- **幅の上書き。** Verilator 5.054 では、`#(.N(3'd4))` は、直接の実行で N を既定の型（32 ビット、符号つき）のままにします。そのため上の規則は、そこでは W がそれを受け付けると期待し、W はそうします。kirimasim では、M2 の表のとおり拒まれます。
- **Verilator でも、行列は壊れたラッパーを見分けます。** 2026-12-07 に手で変えた次のラッパーは失敗します：
  - グループ *now* をノンブロッキング代入で書いたもの。
  - グループ *after NBA* をブロッキング代入で書いたもの（クロックを持つ設計で。組み合わせの設計はそのグループに出力を持ちません）。
  - W のポートを符号なしにしたもの。

  M が終わった呼び出しの中でモデルが final 手続きを走らせていた `d0930245` の kirimasim は、終わりの 6 行で失敗します。
- **消毒器つきの build。** 試験はそこでも動きます。macOS では、そういう build のライブラリは消毒器のランタイムを持ちます。消毒器なしで作った Verilator のプログラムは、`tests/embed` のカウンターの ASan のライブラリを読み込み、dev の build のライブラリが与えるものを出しました（2026-12-07）。Linux の Clang 23.1.6 では、ライブラリはランタイムを、読み込む側のプログラムに任せます（2026-12-19）。ASan では、ライブラリがランタイムのデータを参照するので、そのプログラムは起動しません。UBSan では、参照するのが関数だけなので起動しますが、ライブラリに誤りがあると、報告の代わりに未定義のシンボルで終わります。そのため消毒器つきの build では、ホストを build のコンパイラーで作り、そのランタイムをリンクします（`tests/embed/verilator_host.py`）。これで `embed/wrapper_matrix_verilator` と `embed/wave_matrix` は、Linux の Clang 23.1.6 の ASan と UBSan の build、GCC 13.3.0 の UBSan の build で通ります。
- **時間。** 38 行は、保守者の Mac の 18 のジョブで約 21 秒かかります。そのほとんどは Verilator の C++ の build です。

### 試験

- `embed/wrapper_matrix_verilator`（CTest、ラベル `Cli`）：CMake が `verilator` を見つけないところでは skip します。
- `embed/wrapper_matrix`：kirimasim での同じランナー。パラメーターの規則を M2 の表と突き合わせるようになりました。

## 段階 2：Linux

保守者の Linux の機械が 2026-12-07 に埋め込みの試験を動かしました。WSL2 の Ubuntu 24.04、AMD Ryzen 9 7950X、Clang 23.1.6 でビルドした 91eec165 の kirimasim、Verilator 5.054（リリース版をそこでビルドしたもの。保守者は 5.055 devel も認めていました）です。32 すべてが通りました。76 行の `embed/wrapper_matrix`、38 行の `embed/wrapper_matrix_verilator`、Verilator のホストを含む 72 ファイルの `embed/wave_matrix`、`embed/exit`、`embed/names`、`cli/lib_create`、`embed` の 26 の単体試験です。段階 3 と合わせて、M3 の出口を満たします。Verilator での行列が macOS と Linux で通り、CI が決まりました。

## 段階 3：CI

- **測ったこと。** ワークフロー `Verilator install time` を 2026-12-07 に手で 1 回動かしました（run 47711806857、イメージ `macos-26-arm64` 20261130、Homebrew 7.0.17）。`brew install verilator` は Verilator 5.054 のボトルを 7 秒でダウンロードして展開しました。
- **決めたこと。** M0 の承認項目 5 は、CI をその時間から決めるとしていました。保守者は 2026-12-07 にすべての推奨を承認しました。CI の macOS の dev のジョブは、構成の前に Homebrew から Verilator を入れるので、`embed/wrapper_matrix_verilator` と `embed/wave_matrix` の Verilator のホストが push のたびに動きます。ほかの macOS のジョブと Linux のジョブは何も入れません。Ubuntu 24.04 の Verilator は 5.020 で（M0）、そこで 5.054 をビルドする時間は測っていません。Linux では `embed/wrapper_matrix_verilator` はスキップされ、保守者の Linux の機械がそれを動かします（段階 2）。
- **数。** README の数は、試験がスキップされない macOS の dev のジョブから取るようにしました。保守者の Mac で `tools/local_ci.py` が確かめるのと同じ条件です。Linux の dev のジョブは、数に対してスキップされた試験を 1 つ見つけていました（run 47702213350）。

## 確認していないこと

- 5.054 以外の Verilator の版。
- Linux の GCC の ASan の build での Verilator の行列。
