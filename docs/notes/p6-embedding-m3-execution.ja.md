# 埋め込み M3：実装の記録

[English](p6-embedding-m3-execution.md) · 英語版が正本です。この日本語版は英語版に従い、両者が異なるときは英語版が優先します。

日付：2026-12-07。このノートは、[埋め込みの計画](p6-embedding-plan.ja.md)の[承認済みの M3 の提案](p6-embedding-m3-proposal.ja.md)の実装を、段階ごとに記録します（提案 3）。

## 動くもの

| 段階 | コミット | 動くもの |
| --- | --- | --- |
| 1. Verilator での行列 | このノートのコミット | `embed/wrapper_matrix_verilator` が、Verilator を host として M2 の行列を動かします。38 行で、それぞれ macOS の Verilator 5.054 で、Verilator の直接の実行と同じです（2026-12-07） |
| 2. Linux | — | 未着手 |
| 3. CI | `verilator-install.yml` を足すコミット | 手で始めたときだけ動くワークフロー `Verilator install time` が、macOS のランナーで Verilator の Homebrew でのインストールの時間を測る。まだ動かしていない。0.6.0 のリリースの CI がランナーを空けるのを待っている。その後、CI が Verilator で試験を動かすかの決定を保守者に戻す |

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
- **消毒器つきの build。** そういう build のライブラリは消毒器のランタイムを持ち、試験はそこでも動きます。消毒器なしで作った Verilator のプログラムは、`tests/embed` のカウンターの ASan のライブラリを読み込み、dev の build のライブラリが与えるものを出しました（macOS、2026-12-07）。
- **時間。** 38 行は、保守者の Mac の 18 のジョブで約 21 秒かかります。そのほとんどは Verilator の C++ の build です。

### 試験

- `embed/wrapper_matrix_verilator`（CTest、ラベル `Cli`）：CMake が `verilator` を見つけないところでは skip します。
- `embed/wrapper_matrix`：kirimasim での同じランナー。パラメーターの規則を M2 の表と突き合わせるようになりました。

## 確認していないこと

- Linux の Verilator 5.054 での行列（段階 2）。
- 5.054 以外の Verilator の版。
- 消毒器つきの build での Verilator の行列：`tools/local_ci.py` が macOS の ASan と UBSan の build で動かします。ASan つきのライブラリがランタイムを先に読み込む必要があるかもしれない Linux は確かめていません。
