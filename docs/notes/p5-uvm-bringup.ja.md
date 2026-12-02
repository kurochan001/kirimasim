# P5.0：UVM ライブラリの立ち上げ

[English](p5-uvm-bringup.md) · 英語版が正本で、これはその日本語版です。食い違ったときは英語版に従います。

日付：2026-12-02。基準 `0444094d`。[P5.0 提案](p5-uvm-inventory-proposal.ja.md)（2026-11-29 承認）の項目 1 のノートと項目 2 の台帳で、[P5 計画](p5-plan.ja.md#p5-0)の作業 2〜4 で行いました。固定した UVM ライブラリ、kirimasim のビルドに対して UVM のテスト集を流す方法、`main` での各立ち上げ段階の最初の障害を記録します。`docs/spec/` とコードはどちらも変更しません。

## 固定したライブラリ

kirimasim は UVM ライブラリを同梱も取得もリンクもしません。テスト集 [kirimasim-uvm-tests](https://github.com/kurochan001/kirimasim-uvm-tests) が `third_party/uvm.lock` でそれを固定し、`tools/fetch_uvm.py` で `third_party/uvm/<version>/`（コミットしない）に取得して、中身を確かめます。テスト集のコミット `8d22fb4c` で読んだロックファイルの項目は次のとおりです。

| 項目 | 値 |
| --- | --- |
| リリース | Accellera UVM 2020.3.1（IEEE 1800.2-2020 向け） |
| リポジトリ | `https://github.com/accellera-official/uvm-core` |
| タグとコミット | `2020.3.1`、`78c06547a2a0a29b3dc9dcafae62b75b2ff61544` |
| ロックファイルが記録するライセンス | Apache-2.0 |
| ファイル数と中身の SHA-256 | 326、`82e9ce0de0d8dfcae0fcc68a9115b5f3c79859af78443b88a4d754ffd918fb2b` |

**ライセンスの確認：** 保守者が、固定したコミットのライブラリの `LICENSE.txt` と `NOTICE.txt` から確認する（未確認）。それまで、上のライセンスはロックファイルの記録にすぎません。kirimasim はライブラリを同梱もリンクもしないので、`THIRD_PARTY_NOTICES.md` は変わりません。ライブラリをコミットするならそれが変わり、先に承認が要ります。

## ビルドに対してテスト集を流す

テスト集の段階、その代表の組、各段階の言語機能は、テスト集の [kirimasim の立ち上げ段階](https://github.com/kurochan001/kirimasim-uvm-tests/blob/main/docs/kirimasim-stages.ja.md)にあります。kirimasim-uvm-tests を取り出し、ライブラリを取得した状態で、次のように流します。

```sh
python3 tools/fetch_uvm.py
python3 tools/run_kirimasim.py --kirimasim <kirimasim>/build/release/src/driver/kirimasim -j 4 \
  --json results.json $(python3 tools/kirimasim_stages.py short)
```

ランナーは、各テストを `kirimasim --timescale=1ns/1ps +incdir+<uvm>/src -DUVM_NO_DPI <uvm>/src/uvm_pkg.sv <test>.sv` としてコンパイルし、`UT: ` で始まる行だけを比べます。コード 2 と `error: unsupported:` で終わる実行は未対応として報告します。ランナーにはシードのオプションがありません。P5.1 の確認点は、シード 1 と 73 で一致する必要があります（[P5.0 提案](p5-uvm-inventory-proposal.ja.md#p51-の-3-つの確認点)）。下の実行では、ランナーの `--kirimasim` に、kirimasim を `--seed=1` か `--seed=73` とランナーの引数で起動する 2 行のシェルスクリプトを渡しました。

これらの実行は手元で行います。kirimasim の CI でライブラリを取得するには、先に承認が要ります。

## 2026-12-02 の実行

kirimasim 0.4.0 の `4133d0df`（基準まで `src/` は変わっていない）、Release、macOS arm64。[記録](../measurements/2026-12-02/uvm-bringup-0.4.0.json)

- **P5.0 提案の 10 個の静的到達のプローブ**は、2026-11-29 の 0.3.0 と同じ終了コード、出力、診断を返しました。何も届かないクラスやメソッドは何も費やさず（v1、v2、v5、v9）、解かれない制約も何も費やさず（v4）、静的な記憶域は必ず下ろされます（v6）。
- **7 つの段階の代表の組の 31 本**は、シード 1 でも 73 でも、すべて同じ宣言 `src/base/uvm_policy.svh:51:19` でコード 2 で終わりました：`variable of type 'uvm_pkg::uvm_object$[uvm_pkg::uvm_object_wrapper]' (not implemented yet)`。実行時の検査に届くものはありません。
- **その宣言に要るもの。** クラスのハンドルを添字とする、オブジェクトのハンドルの連想配列です（1800-2023 7.8.3）。テスト集が 2026-12-02 に 0.4.0 で調べたところ、連想配列は整数の添字でも、クラスのメンバーでもモジュールのスコープでも（`int values[int]`）、シミュレーションで拒否されます。`parse` はそれらを受け付けます（[kirimasim の立ち上げ段階](https://github.com/kurochan001/kirimasim-uvm-tests/blob/main/docs/kirimasim-stages.ja.md)）。そのため最初の障害は、仕組みとしての連想配列で、ライブラリが宣言する添字の種類から始めます。

## 段階ごとの障害の台帳

各段階について、その代表の組が `main` で最初に出会う診断と、その仕組み、節、それを扱うマトリクスです。障害を直した行は下の履歴に移り、その段階には次の障害が入ります。

| 段階 | 代表の組のテスト | `main` での最初の障害 | 仕組み | IEEE 1800-2023 | マトリクス |
| --- | ---: | --- | --- | --- | --- |
| 0・`uvm_pkg` だけ | 1 | `src/base/uvm_comparer.svh:116:16`、未対応の型：入れ子の連想配列の要素としてのアンパック構造体（`state_info_t m_recur_states[uvm_object][uvm_object][...]`） | アンパック構造体のコンテナ | 7.2、7.8、7.10 | まだない。修正とともに書く |
| 1・最小の `run_test` | 5 | 同じ | 同じ | 同じ | 同じ |
| 2・ファクトリ | 5 | 同じ | 同じ | 同じ | 同じ |
| 3・`config_db` | 5 | 同じ | 同じ | 同じ | 同じ |
| 4・シーケンス | 5 | 同じ | 同じ | 同じ | 同じ |
| 5・TLM | 5 | 同じ | 同じ | 同じ | 同じ |
| 6・レジスタ層 | 5 | 同じ | 同じ | 同じ | 同じ |

kirimasim-uvm-tests の段階の表は、クラスのハンドルを添字とする連想配列を、ライブラリが自分のコードで使う段階 2 に置いています。静的な記憶域がそれを段階 0 で必要なものにします。これはそのリポジトリでの理由付きの上書きで、ここでの変更ではありません。

### 各段階が出会うもの全体

1 回の実行で、届く未対応の宣言をすべて報告するようになったので（[提案](p5-unsupported-declarations-proposal.ja.md)）、台帳には各段階の代表の組が出会うライブラリの中の箇所も、仕組みごとに数えます。箇所は段階ごとに 1 回数え、段階どうしは重なります。

| 段階 | 箇所 | `std::semaphore` | `std::mailbox` | クラスのイベントのプロパティ | アンパック構造体 |
| --- | ---: | ---: | ---: | ---: | ---: |
| 0 | 15 | 5 | 1 | 4 | 5 |
| 1 | 15 | 5 | 1 | 4 | 5 |
| 2 | 15 | 5 | 1 | 4 | 5 |
| 3 | 16 | 5 | 1 | 5 | 5 |
| 4 | 33 | 5 | 18 | 5 | 5 |
| 5 | 34 | 5 | 18 | 6 | 5 |
| 6 | 55 | 24 | 18 | 6 | 7 |
| すべての段階 | 56 | 24 | 18 | 7 | 7 |

2026-12-02 のその日の P5.1 の作業（あらゆるキーの種類の連想配列、クラスのハンドルのキーと要素、オブジェクトが持つコンテナ、コンテナを持つエントリ、クラスのプロパティと仮想メソッドの引数としてのアンパック構造体、`process` クラス）の後に測りました（[記録](../measurements/2026-12-02/uvm-unsupported-places-after-p51.json)）。連想配列と `std::process` はもう出てきません。アンパック構造体は、コンテナ（キューと連想配列）の要素と、パラメータ化されたクラスの仮想関数の戻り値（`uvm_queue#(T)::get`）です。箇所の数から、P5.1 が次に要るのは、組み込みのセマフォとメールボックス（15.3、15.4）、クラスのプロパティとしてのイベント（15.5）、アンパック構造体のコンテナです。

### 履歴

- **2026-12-02、すべての段階の最初の障害：** `src/base/uvm_policy.svh:51:19`、クラスのハンドルを添字とする連想配列。3 つの[連想配列の提案](p5-associative-arrays-proposal.ja.md)（[クラスのハンドル](p5-associative-class-handles-proposal.ja.md)、[エントリへの参照](p5-associative-entry-references-proposal.ja.md)）と、マトリクス `gen_associative_methods_matrix.py`、`gen_associative_class_matrix.py`、`gen_associative_entry_matrix.py` で直しました。その作業の前に各段階が出会ったもの全体の表（[記録](../measurements/2026-12-02/uvm-unsupported-places.json)）：

  | 段階 | 箇所 | 連想配列 | `std::process` | `std::semaphore` | `std::mailbox` | クラスのイベントのプロパティ | そのほか |
  | --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
  | 0 | 43 | 34 | 8 | 0 | 0 | 0 | 1 |
  | 1 | 88 | 41 | 41 | 1 | 0 | 4 | 1 |
  | 2 | 54 | 34 | 19 | 0 | 0 | 0 | 1 |
  | 3 | 88 | 41 | 41 | 1 | 0 | 4 | 1 |
  | 4 | 134 | 45 | 79 | 4 | 1 | 4 | 1 |
  | 5 | 98 | 45 | 41 | 1 | 6 | 4 | 1 |
  | 6 | 108 | 62 | 32 | 5 | 1 | 5 | 3 |
  | すべての段階 | 176 | 62 | 92 | 8 | 6 | 5 | 3 |

  「そのほか」は、`string` のメンバーを持つアンパック構造体の型（`uvm_printer.svh:339`、`uvm_reg_model.svh:373`）と、連想配列の要素の型（`uvm_reg_map.svh:130`）です。したがって P5.1 の仕組みは、箇所の多い順に、`process` クラス（9.7）、連想配列（7.8、7.9）、組み込みのセマフォとメールボックス（15.3、15.4）、クラスのプロパティとしてのイベント（15.5）、2 つのアンパック構造体の型です。

## 次にすること

最初の障害は、今はアンパック構造体のコンテナです。箇所の数から、次の仕組みはセマフォとメールボックス、クラスのプロパティとしてのイベント、アンパック構造体のコンテナで、それぞれが[P5 計画](p5-plan.ja.md#work-order)の順序で、1 つずつの提案になります。
