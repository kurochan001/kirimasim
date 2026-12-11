# P7：UVM の作業負荷、最初の実行

[English](p7-uvm-workloads.md) · この日本語版は英語版の訳です。英語版が正本で、食い違うときは英語版に従います。

日付：2026-12-07。[P5 の決定 16](p5-exit.ja.md#decisions) は、PERFORMANCE 2 の UVM の作業負荷として、それぞれ MIT ライセンスの mbits-mirafra の AVIP を 3 つ選び、kirimasim で動くかどうかを P7 に残しました。この文書は最初の実行と、そこから出た 2 つの問いを記録します。時間は測っていません。実行には dev ビルドを使い、PERFORMANCE 5.3 の測定は問いの後に行います。

## 動かし方

- **作業負荷：** 決定 16 のコミットの `apb_avip`（`main` の `b9e0f885`）、`spi_avip`（`main` の `04d4c3ad`）、`i3c_avip`（`production` の `1b0637b2`）。リポジトリの外に clone しました。ここには何も写していません。
- **ライブラリ：** [kirimasim-uvm-tests](p5-uvm-bringup.ja.md) が固定して動かすのと同じ、`UVM_NO_DPI` つきの Accellera uvm-core 2020.3.1。
- **コマンド：** AVIP の `sim/` から `kirimasim --timescale=1ns/1ps +incdir+<uvm>/src -DUVM_NO_DPI <uvm>/src/uvm_pkg.sv -f <AVIP のコンパイル一覧> +UVM_TESTNAME=<試験>`。macOS で、Z3 を含む dev ビルドです。

## 分かったこと

| AVIP | 結果 |
| --- | --- |
| `apb_avip`、`i3c_avip` | どちらの基本の試験も `uvm_test_done.set_drain_time` を呼びます。uvm-core 2020.3.1 はクラス `uvm_test_done_objection` を残していますが、`uvm_test_done` は宣言していません。そのため、このライブラリではどのツールでもこの名前は未宣言になり、slang がそれを報告します。UVM 1.2 のライブラリか、ソースの書き換えが必要で、このプロジェクトは書き換えをしません（問い 1） |
| `spi_avip` | `--compat=vcs`（または `all`）が要ります。2 つの `$sformatf` が、書式が使う最後の引数の後に空の引数で終わり、既定のプロファイルでは slang がそれを引数が多すぎると報告します。その後、3 つの構文が未対応としてコンパイルを止め、今は実装しました（下記）。`SpiBaseTest` は 100 ns で終わりまで動き、終了コード 0 で、AVIP のスコアボードの `UVM_ERROR` が 1 つ出ます。比べる転送が 1 つもなかったというものです。基本の試験はシーケンスを始めません。ほかのツールで AVIP が同じことを報告するかは確かめていません。`SpiSimpleFd8BitsTest` は 110 ns で `UVM_FATAL`「Randomization failed」で終わります（問い 2） |

`spi_avip` の 3 つの構文は、それぞれの決まりが指す 1 か所で、行列とともに直しました。

| 構文 | 決まり | コミット | 行列 |
| --- | --- | --- | --- |
| `dist` の範囲の端としての `$`：`[11:$] :/ 6` | 11.4.13、18.5.3 | `e6451926` | `gen_constraint_unbounded_matrix.py`、24 試験 |
| メソッドの中で、クラスのプロパティ `p` の `std::randomize(p)` | 18.12、8.11。SIR_SPEC 5.8 を改訂 | `be741710` | `gen_std_randomize_property_matrix.py`、17 試験 |
| 仮想インターフェース越しに書く、インターフェースのクラスハンドルの変数：`bfm.proxy = this` | 25.9。P5.4 の提案の項目 3 | `8d7209c1` | `gen_interface_class_handle_matrix.py`、12 試験 |

## 保守者への問い

1. **`apb_avip` と `i3c_avip` の UVM ライブラリ。** (a) この 2 つのために、uvm-core 2020.3.1 と同じ扱いで、UVM 1.2 のライブラリを 2 つ目の外部の試験用ライブラリとして承認する。そのライセンスと入手先はまだ確かめていません。(b) `spi_avip` だけを測り、ほかの 2 つは、このプロジェクトが使わないライブラリを必要とすると記録する。おすすめは、今は (b) で、作業負荷 1 つでは PERFORMANCE 2 に足りないときだけ (a) にすることです。
2. **`randomize() with` の中のハンドル越しの名前。** 試験は `req.randomize() with { req.cs[0] == 0; req.masterOutSlaveIn.size() == 1; ... }` と書きます。18.7 によれば、`req.cs` は `req` のクラスの中では解決しないので、呼び出しのスコープから、ハンドル `req` 越しに解決します。そのハンドルは乱数化するオブジェクトを指しています。kirimasim は、オブジェクト自身以外のハンドル越しのプロパティを状態の値として扱うので（`Lowerer::constraintName`）、`req.cs[0] == 0` は呼び出し前の `cs` の値を比べ、問題には解がありません。読み方は 2 つです。(a) 今のとおり、別のハンドル越しの名前は状態の値で、試験は失敗する。(b) 呼び出しの始めに、乱数化するオブジェクトかその `rand` ハンドルのオブジェクトを指しているハンドル越しのプロパティは、その乱数の変数である。(b) はハンドルが実行時にしか分からないので実行時の確認が要り、RANDOMIZE_SPEC の改訂も要ります。規格がどちらを意図しているかは確かめていません。18.7 はそのような名前がどこで解決するかを述べますが、たどり着いた変数が乱数かどうかは述べていません。おすすめは、`spi_avip` の転送の試験はどれもこの書き方で乱数化するので、測定の前に決めることです。

**2026-12-07 に決定**（保守者による）：問い 2 は読み方 (b) をとります。規則、RANDOMIZE_SPEC の変更、最初の一切れは[提案](randomize-handle-proposal.ja.md)にあり、2026-12-08 に承認されました。

**2026-12-08 に決定**（保守者による。おすすめのとおり）：問い 1 は (b) をとります。PERFORMANCE 2 は今は `spi_avip` を測り、`apb_avip` と `i3c_avip` は、このプロジェクトが使わない UVM 1.2 のライブラリが要るものとして記録します。(a) は、作業負荷 1 つでは足りないと分かったときにだけ戻します。

## 再実行、2026-12-11

`2fc029a5` のビルドは 23 個のマスターシーケンスにある `$countones(req.cs)` でコンパイルが止まりました。制約を下ろす処理を加えた `708df0c4` では、2 件とも `$finish` まで動き、終了コードは 0 でした。Z3 有効の macOS arm64 の dev ビルド、シード 0、`spi_avip` の `04d4c3ad`、Accellera UVM 2020.3.1（`78c06547`、`UVM_NO_DPI`）で再実行しました。`--compat=vcs` と `--timescale=1ns/1ps` を指定し、`sim/synopsysSim` で `-f ../SpiCompile.f` を使いました。

- `SpiBaseTest` は 100 ns で終了しました。最初の実行と同じく、MOSI の比較対象がなかったため、スコアボードは `UVM_ERROR` を 1 件出しました。
- `SpiSimpleFd8BitsTest` は 2,210 ns で終了しました。MOSI と MISO のバイト照合は各 5 件成功し、失敗は 0 件でした。`UVM_ERROR` と `UVM_FATAL` は 0 件でした。終了時に未完了のアサーション試行が 4 件ありました。

転送試験は PERFORMANCE 5.3 の計測に進める状態です。今回の実行では動作を確認しました。同じ日の最初の時間測定は、転送試験を 3 つ加えて[基準測定の文書](p7-uvm-baseline.ja.md)にあります。

## 確かめていないこと

- `SpiBaseTest` の `UVM_ERROR` が、ほかのツールで AVIP が報告するものと同じか。
- 問い 2 の後の、`spi_avip` のほかの試験。
- UVM 1.2 のライブラリのライセンスと入手先。
