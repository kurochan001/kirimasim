# P8 計画：Python ライブラリを通したデザイン照会

[English](p8-design-introspection-plan.md) · 英語版が正本で、これはその日本語版です。食い違ったときは英語版に従います。

日付：2026-11-29。基準 `c502ebf9`。2026-12-13 に計画と M1 の項目 1〜4 を承認。M1b 以降の仕様には個別の承認が必要です。このノートでは `docs/spec/`、`CLAUDE.md`、コードのいずれも変更しません。必要な改訂は「この計画に必要な承認」に挙げ、人の承認を受けてから行います。

## 目的

P8 では、シミュレーションを実行せずに、エラボレーション済みのデザインを照会できるようにします。任意のインスタンスについて、次の情報を読めます。

- 各ポートの名前、方向、種類（ネットか変数か）、幅、宣言した範囲。範囲は packed と unpacked のすべての次元について、評価済みの左端と右端を書いた順で持ちます。これにより `[31:16]`、`[15:0]`、`[0:15]` を区別できます。
- 各ポートがインスタンスの内側で何につながるか（low connection）と、外側で接続された式（high connection。ある場合）。
- 各パラメータのオーバーライド後の実効値（順序指定と名前指定のパラメータ値の割り当て、`defparam`）と、どの方法でオーバーライドされたか。`localparam`、`string`、`real`、型パラメータを含みます。

照会の結果はファイルに保存して後で読み直せるようにし、多くの問い合わせをするスクリプトが毎回エラボレーションしなくて済むようにします。

利用者は、このためのスクリプトを Python で書きます。kirimasim は Tcl などのインタプリタを組み込みません。

## 決定事項

1. スクリプトのインターフェースは Python にします。検証のスクリプトは Python で書かれることが多く、このリポジトリのツールもすでに Python です。テストは、既存の Python のテストと同じく標準ライブラリの `unittest` で書けます。インタプリタを組み込むと `kirimasim` の実行ファイルにそれをリンクすることになり、依存も増えます。Python ライブラリなら kirimasim を呼び出す側になるので、実行ファイルはそのままです。
2. 意味は 1 か所で決めます。C++ の照会コアが、エラボレーション済みデザインのモデルを 1 つ作ります。すべての出力（`inspect` コマンドのテキストと JSON、M2 の VPI 静的オブジェクト、Python ライブラリ）はそのモデルの見え方の違いにすぎず、独自の規則を持ちません。`CLAUDE.md` の「意味は 1 か所で決め、症状の形ごとに直さない」に従います。
3. 情報源は SIR ではなく slang のエラボレーション結果です。SIR は 2 つのネットをつなぐポートを 1 つのネットに畳み込む（SIR_SPEC 3.5）ため、SIR からは low/high connection と宣言した範囲を復元できません。パラメータの値は、いずれにしても slang が決めます。SIR を使うのは後の段階で、値にアクセスするためにハンドルを実行時の記憶域に対応させるとき（[P9](p9-simulation-control-plan.ja.md)）だけです。
4. 用語は IEEE 1800-2023 の 37 章のオブジェクトモデルに合わせます（ポート、low/high connection、範囲、typespec、パラメータ、size・direction・vector・local parameter・constant type などのプロパティ）。規格の名前を使うことで、M2 で同じモデルを VPI からも出せます。また、kirimasim が特定のツールのインターフェースではなく規格に結び付きます。kirimasim は商用ツールのスクリプトインターフェースを写しません。
5. 最初の Python ライブラリは、`kirimasim inspect` の JSON を読む純 Python とし、標準ライブラリ（`subprocess`、`json`、`dataclasses`）だけを使います。ネイティブ拡張モジュールは計画しません。シミュレーション中のアクセスは [P9](p9-simulation-control-plan.ja.md) の制御プロトコルを通します。
6. 保存するのは slang の AST ではなく照会モデルです。slang の `--ast-json` は書き出し専用で、ピン留めした slang（`8970e0b1`）には AST を読み戻して `Compilation` を作り直す方法がありません。kirimasim は slang を改変せずに使います。また、どの問い合わせにも必要なのは照会モデルなので、それを保存すれば足ります。

## 層の構成

![slang のエラボレーションの結果から作る 1 つの照会モデルと、その見え方である inspect、保存したデータベース、Python ライブラリ、VPI の静的オブジェクト。](../diagrams/p8-design-model.ja.svg)

モデルの型には slang の型を出しません。ビルダーが slang のシンボルからモデルを作ります。`kernel` は slang に依存してはならない（`CLAUDE.md` の「ライブラリの依存の規則」）ので、こうしておけば M2 でカーネルの VPI ホストがモデルを使えます。M2 でモデルをカーネルへどう渡すか（たとえば、driver が埋めるカーネル側の表）は、M2 の提案書で決めます。

## 範囲

### オブジェクト

| オブジェクト | 補足 |
| --- | --- |
| module・interface・program のインスタンス | generate ブロック内のインスタンスとインスタンス配列を含む |
| generate スコープ | 階層の途中の段として |
| ポート | ANSI と非 ANSI のポート、`.a(x[3:0])` のような明示的なポート式、`.b({p, q})` のような連結ポート、null ポート、interface ポート |
| low connection の先 | インスタンス内のネットか変数、またはポート式 |
| high connection | 接続された式のテキストと、単純な名前ならそのオブジェクト |
| 範囲 | 次元ごとに 1 つ、外側から順 |
| typespec | bit、logic、組み込みの整数型、packed 配列、typedef 名、packed の構造体と共用体、列挙型（M1 では名前と幅。メンバーとリテラルは M5）、`real`、`string` |
| パラメータ | 値パラメータ。`localparam` と本体で宣言したパラメータを含む |
| 型パラメータ | 束縛された型と、その typespec |

### プロパティと関係

- 共通：名前、完全な階層名、定義名（インスタンスの場合）、ソースのファイルと行。
- インスタンス：定義がどこから来たか。定義の種類、ソースのファイルと行、ソースライブラリ、タイムスケール（`DefinitionSymbol::definitionKind`、`sourceLibrary`、`timeScale`）と、`bind` 指示で作られたインスタンスか（直接か、親を通してか。`InstanceFlags::FromBind`、`ParentFromBind`）。`-y`、`--libdir`、config を使うときに、モジュールが実際にどのファイルから来たかが分かり、`bind` で足したチェッカーの一覧にもなります。
- ポート：方向（`input`、`output`、`inout`、`ref`）、ビット単位の size、scalar か vector か、ポートの番号、明示的に名前を付けたポートか、low connection がネットか変数か。
- 範囲：評価済みの左端と右端を書いた順で持つ（符号付き整数）。向きは利用者がここから読み取ります。
- パラメータ：local かどうか、どの方法でオーバーライドされたか（パラメータ値の割り当て、`defparam`、なし）、定数の種類（整数、実数、文字列）。値は、整数なら 10 進と 2 進のテキスト（2 進は X と Z を保つ）、`real` なら往復で同じ値に戻る最短の 10 進テキスト、`string` ならその文字列。
- 型パラメータ：束縛された型のテキスト、size（ある場合）、typespec。

### 対象外

- Tcl と、商用ツールと互換のコマンド名。
- ドライバ・ロード・プリミティブと、M7 のポートの連鎖を超えるネットリストの照会。[P14](p14-integrated-debug-plan.ja.md)（2026-12-01 に提案）が、自身の提案書を通して、保存したデータベースにドライバ、ロード、回路図のグラフを足します。
- シミュレーション中に変わる値、コールバック、波形（これらは [P9](p9-simulation-control-plan.ja.md) で扱う）。
- クラス、covergroup、アサーションのオブジェクト。
- M1 での unpacked の構造体と共用体のメンバー（名前と幅だけを出す。M5 で足す）。
- デザインへの書き込み。
- 商用ツールとの結果の比較（`CLAUDE.md` の「公開リポジトリに入れてはいけないもの」）。

## マイルストーン

| マイルストーン | 内容 | 完了条件 |
| --- | --- | --- |
| M1 | 照会モデルと、slang からモデルを作るビルダー。テキストと JSON を出す `kirimasim inspect`。INTROSPECTION_SPEC | 下のテストデザインが期待値の表のすべての値を出す。JSON スキーマと CLI の改訂が承認されている。出力が実行ごとに、また dev と release のプリセットの間で同一 |
| M1b | 保存するデザインデータベース：`--depth=all -o <ファイル>` で、入力の指紋（fingerprint）付きで階層全体を書き出す。Python ライブラリはそれを開き、指紋が一致しないときだけエラボレーションし直す | 指紋のテストの組み合わせのすべてで、入力ファイル・オプション・kirimasim の版・slang のピンの変化を検出する。Ibex と CVA6 でエラボレーション時間、読み込み時間、ファイルの大きさを測って記録し、その結果でファイル形式を確定するか変える |
| M2 | モデルから出す VPI 静的オブジェクト：ポート・パラメータ・範囲の反復、low/high connection、typespec、パラメータへの `vpi_get_value` | C plugin がテストデザインについて `inspect` と同じ情報を出す。シミュレーションを実行しても同じハンドルが有効なまま。M2 の開始前に、P5 の「残り VPI」との分担を決める |
| M3 | Python ライブラリ `kirimasim.introspect`：使いやすい上の層（`Design`、`Instance`、`Port`、`Range`、`Parameter`）、37 章の用語を使う下の層（`handle_by_name`、`iterate`、`get`）、M1b のキャッシュを使う `open` | ポートとパラメータの一覧、1 インスタンスの詳細、1 ポートの診断を行う例のスクリプトがすべて動く。`unittest` のテストでライブラリと M1 の JSON を照合する |
| M4（P9 へ移した） | シミュレーション中のアクセス：値、書き込み、ブレークポイント。ネイティブ拡張モジュールではなく [P9](p9-simulation-control-plan.ja.md) の制御プロトコルを通す | P9 を参照 |
| M5（別途提案） | 型の詳細、パッケージ、内部の信号 | 「設計と検証のための追加のマイルストーン」を参照 |
| M6（別途提案） | 2 つのデータベースの比較と、パラメータの組の一覧 | 同上 |
| M7（別途提案） | ポートをまたぐ接続と、接続の報告 | 同上 |
| M8（別途提案） | Python での生成と波形のデコード | 同上 |

M1 は SIR にも実行層にも依存しないので、P4 と並行して始められます。M2 は P5 の「残り VPI」と重なります。P5 が M2 のオブジェクトを引き受けるか、M2 を先に済ませて P5 がその上に作るかのどちらかです。M1b には M1 が、M3 には M1 が必要です（M3 のキャッシュは M1b を使います）。M5 と M7 には M1 が、M6 には M1b と M3 が、M8 には M3 と M5 が必要です。モデルの C++ インターフェースは、P6 の `lib-create` が公開しうるものの一部になります。この点からも、slang の型をモデルに出さないようにします。

## `inspect` コマンド（CLI の改訂案）

```text
kirimasim inspect [input options] <file>...
    --instance=<hierarchical path>   repeatable; without it, every top-level instance
    --depth=<n>|all                  levels of child instances to include (default 0)
    --format=text|json               default text
    -o <file>                        write to the file instead of standard output (M1b)
```

- 入力のオプションは、`parse` と同じく CLI.md 2.1 のものです。これにより、シミュレーションするときとまったく同じ条件でエラボレーションされます。
- `--format=json` のとき、標準出力には JSON の文書だけを出し、診断は標準エラーに出します。
- 存在しないインスタンスのパスは入力の誤り（終了コード 2）とし、そのパスを示す診断を出します。
- 「隠れたつまみを作らない」に従い、これ以外のオプションで出力は変わりません。

## 保存するデザインデータベース（M1b）

**2026-12-18 のレビューを反映した提案。** M1 は標準出力までを扱います。以下の `-o`、キャッシュ、索引は M1b 以降の提案です。実装前に [CLI](../spec/CLI.ja.md) と [照会仕様](../spec/INTROSPECTION_SPEC.ja.md) の改訂を別途承認します。

### 保存と再利用

- `kirimasim inspect --depth=all --format=json -o design.json` で、索引なしでも復元できる JSON を保存します。Python が読み、C++ の JSON リーダーは追加しません。出力は同じディレクトリの一時ファイルへ順次書き込み、書き込みとクローズに成功した後で置き換えます。中断や容量不足で有効な保存結果を失わないことを試験します。
- `database` に対象範囲を記録します。全トップ、深さ all、`--instance` 指定なしの場合だけ完全なキャッシュとして扱います。部分出力には選択条件を残します。M3 の `ki.load` は保存した範囲を読むだけで、`ki.open` は完全性と鮮度を確認します。古い形式、破損、必要な情報の欠落、`refresh=True` の場合は再エラボレーションします。
- 入力オプションの順序、相対パスの基準、入れ子を含む `-f`、ソース、インクルード、ライブラリの実際の解決先を記録します。driver は既存の SHA-256 で実際に使った内容を識別し、Python は `hashlib` で照合します。kirimasim の版、slang のピン、同じ版の別ビルドも区別します。現行の `--version` だけでは slang のピンを確認できないため、実行ファイルのハッシュを候補とします。
- 以前見つからなかった上位候補も再確認します。`-Ifirst -Ilast` で `last/cfg.svh` を使う例では、`first/cfg.svh` を追加しただけで、既存入力のハッシュが同じまま幅が 8 から 16 に変わりました。`-y`、`--libdir`、`+libext+` でも探索順の変更と候補の追加を試験します。解決先が同じだと確認できなければ再利用しません。
- M3 では一度読んだ設計をパスで索引付けして再利用します。M6 の比較では文字列パラメータを [照会仕様の復元規則](../spec/INTROSPECTION_SPEC.ja.md) で比較します。親子関係には `parentPath` を使います。

### 測定と部分読み込み

| 入力 | インスタンス数 | JSON (MB) | inspect (ms) | 復元 (ms) | RSS (MiB) |
| --- | ---: | ---: | ---: | ---: | ---: |
| Ibex | 33 | 0.306 | 48.3 | 2.8 | 12.8 |
| CVA6 | 332 | 3.290 | 1164.7 | 17.2 | 20.5 |
| generate | 10,001 | 27.662 | 509.2 | 420.8 | 171.0 |
| generate | 50,001 | 138.622 | 2331.3 | 2220.7 | 818.8 |

Linux x86-64、kirimasim 0.6.2、Python 3.12.16 で予備 1 回の後の 5 回の中央値です。既存の[入力記録](../measurements/2026-11-27/p4-coremark-profile.json)と SHA-256 が一致する Ibex 37 ファイルと CVA6 合成ビュー 165 ファイルを使い、CoreMark アダプタは除外しました。生成例は下の `u_core` だけを generate で反復し、出力 2 本を未接続にしました。各子は 6 ポート、6 パラメータです。

`inspect` は全階層の JSON をファイルへリダイレクトした時間です。復元は `json.load`、パス辞書の作成、末尾 1 件の取得を含みます。RSS は Python 全体のピークです。Python 起動と指紋照合は含みません。M1b では UVM も加え、初回保存、指紋照合、全件復元、1 件目の取得、ピーク RSS を分けて再測定します。

5 万個の生成例で、階層パスから JSON 本体の開始バイトと長さを引く索引を試しました。末尾 1 件の読み込みは作成済みの JSON 索引で 28.37 ms、SQLite 索引で 0.51 ms でした。前者を保存後に走査して作ると約 1.16 秒かかりました。この費用と整合性の検査は 1 件の時間に含みません。

大きな設計の部分照会には、出力時に UTF-8 のバイト位置を記録する任意の索引を検討します。本体と索引の世代、範囲、取得したパスを確認し、不一致や破損時は索引を破棄して本体から再構築します。SQLite は必須にしません。M5 の内部信号、M7 の接続、P14 の親から子への列挙とドライバ・ロードの逆引きは別に測定します。

## JSON スキーマ（案）

部分出力の抜粋です。指紋の項目は一部省略しています。

```json
{
  "schema": "kirimasim.introspect/1",
  "tool": {"name": "kirimasim", "version": "0.6.2", "slang": "6a300f10"},
  "database": {
    "selection": {"depth": "all", "instances": ["tb.u_core"], "complete": false},
    "args": ["--top=tb", "core.sv", "tb.sv"],
    "files": [{"path": "core.sv", "sha256": "…"}, {"path": "tb.sv", "sha256": "…"}]
  },
  "instances": [
    {
      "path": "tb.u_core",
      "parentPath": "tb",
      "kind": "module",
      "definition": "core",
      "parameters": [
        {"name": "WIDTH", "kind": "value", "local": false, "override": "assignment",
         "constType": "integral", "value": {"dec": "16", "bin": "00000000000000000000000000010000"}},
        {"name": "T", "kind": "type", "local": false, "override": "assignment",
         "type": {"text": "logic [7:0]", "size": 8}}
      ],
      "ports": [
        {"name": "din", "index": 0, "direction": "input", "lowConnKind": "net",
         "size": 16, "vector": true,
         "type": {"text": "logic [31:16]", "packed": [{"left": 31, "right": 16}], "unpacked": []},
         "lowConn": "tb.u_core.din", "highConn": {"text": "bus", "object": "tb.bus"}}
      ]
    }
  ]
}
```

- フィールドの追加ではスキーマ番号を変えません。フィールドの削除や意味の変更では番号を上げます。
- 読む側は、知らないフィールドを無視します。
- 並びは宣言の順です。実行ごとに変わるもの（アドレス、時間）は書きません。
- 上の `tool.version` は例で、実際の値は実行ファイルの版です。`database` ヘッダーは `-o` のときに書きます。パスは slang が解決したもので、相対パスで与えたものは相対パスのままです。

## テストデザイン

テストデザインは、この計画のために新しく書いたものです（`CLAUDE.md` の「GPL と LGPL のコード、考え方の出典」にある、テストも同じ扱いにするという規則）。

```systemverilog
typedef logic [7:0] byte_t;

module core #(
  parameter int    WIDTH = 8,
  parameter int    BASE  = 0,
  parameter string NAME  = "x",
  parameter real   R     = 1.5,
  parameter type   T     = logic [3:0]
) (
  input  logic [BASE+WIDTH-1:BASE] din,
  input        [31:16]             a_implicit,
  output logic [3:0][7:0]          pk,
  output byte_t [3:0]              pk_td,
  input  logic [0:7]               asc,
  input                            s
);
  localparam int LP = WIDTH * 2;
endmodule

module tb;
  logic  [15:0]     bus;
  wire   [31:16]    ai;
  logic  [3:0][7:0] pk_o;
  byte_t [3:0]      pk_td_o;
  logic  [0:7]      a8;
  logic             s1;

  core #(.WIDTH(16), .BASE(16), .NAME("one"), .R(2.25), .T(logic [7:0])) u_core (
    .din(bus), .a_implicit(ai), .pk(pk_o), .pk_td(pk_td_o), .asc(a8), .s(s1));
  core u_def ();
  core u_dp ();
  defparam u_dp.WIDTH = 4;
  for (genvar g = 0; g < 2; g++) begin : gen
    core #(.BASE(g * 8)) u_g ();
  end
endmodule
```

期待値は、規格の規則から手で導いたものです。M1 の提案書で、各行を挙げた節（ポートの宣言 23.2.2、値パラメータと型パラメータ 6.20、パラメータのオーバーライド 23.10、packed 配列 7.4.1）と照合します。これらの節番号は、まだ規格の本文と照合していません（未確認）。

| 対象 | 期待値 |
| --- | --- |
| `tb.u_core.din` | input、ネット（データ型があり、ネットの種類を書かない `input` は、既定のネットの種類のネット）、`[31:16]`、size 16 |
| `tb.u_def.din` | input、`[7:0]`、size 8 |
| `tb.u_dp.din` | `[3:0]`、size 4（`defparam` による） |
| `tb.gen[0].u_g.din`、`tb.gen[1].u_g.din` | `[7:0]` と `[15:8]`、size 8 |
| `a_implicit` | input、ネット、`[31:16]`、size 16 |
| `pk` | output、変数、packed `[3:0][7:0]`、size 32 |
| `pk_td` | output、変数、packed `[3:0][7:0]`（内側の範囲は `byte_t` から来る。typespec がその名前を持つ）、size 32 |
| `asc` | input、ネット、`[0:7]`（昇順を保つ）、size 8 |
| `s` | input、ネット、scalar、size 1、範囲なし |
| `LP` | local。`u_core` で 32、`u_def` で 16、`u_dp` で 8 |
| `WIDTH` のオーバーライドの方法 | `u_core` は割り当て、`u_dp` は `defparam`、`u_def` はなし |
| `u_core` の high connection | `bus`、`ai`、`pk_o`、`pk_td_o`、`a8`、`s1` |
| `u_core` の `NAME`、`R`、`T` | `"one"`、2.25、size 8 の `logic [7:0]` |
| `u_def` の `NAME`、`R`、`T` | `"x"`、1.5、size 4 の `logic [3:0]` |

M1 で追加するケース：非 ANSI のモジュール、明示的なポート式、連結ポート、null ポート、modport 付きの interface ポート、インスタンス配列、unpacked 配列のポート、packed 構造体の型のポート。

slang は、パラメータの等しいインスタンスの本体を共有します（instance caching。既定で有効、`CompilationFlags::DisableInstanceCaching` で無効になる）。kirimasim はこれを無効にしていません。そこでビルダーは `InstanceSymbol` をたどり、すべてのパスをそのたどり方から作ります。共有された本体の中のシンボルからパスを作ることはしません。単体テストで、テストデザインを caching ありとなしで作り、2 つのモデルを比べます。これはビルダーのテストで、利用者向けのオプションではありません。

## 期待値の確かめ方

- 規格で決めます。すべての期待値に、その節を書きます。
- slang の `--ast-json` に `--ast-json-scope` と `--ast-json-detailed-types` を付けると、フロントエンドが決めた内容を見られます。ただし kirimasim は同じフロントエンドを使うので、独立した参照にはなりません。
- このプロジェクトがすでに参照に使っている Icarus Verilog 13.0 は、VPI を通してポートの方向と size を見るのに使えます。使うのは実行した結果だけです（クリーンルーム）。規格と食い違う場合は、そのケースを比較から外し、理由を記録します。
- Surelog と UHDM（Apache-2.0）は独立した参照になりえます。新しいツールを入れることになるので、先に人の承認が要ります。承認までは使いません。
- 商用ツールは使いません。

## ビルダーが使う slang のメンバー

ピン留めした slang `8970e0b1` のヘッダーで確認しました（`include/slang/ast/symbols/PortSymbols.h`、`InstanceSymbols.h`、`ParameterSymbols.h`、`include/slang/ast/types/Type.h`、`AllTypes.h`、`include/slang/numeric/ConstantValue.h`、`include/slang/ast/Compilation.h`、`include/slang/ast/Symbol.h`）。

| 必要なもの | slang |
| --- | --- |
| インスタンス | `InstanceSymbol::body`、`getDefinition()`、`isTopLevel()`、`getPortConnection()`。`InstanceArraySymbol`。`Symbol::getHierarchicalPath()` |
| ポート | `InstanceBodySymbol::getPortList()`。`PortSymbol::direction`、`internalSymbol`、`getInternalExpr()`、`getType()`、`isNullPort`、`isAnsiPort`。`MultiPortSymbol::ports`、`direction`。`InterfacePortSymbol::interfaceDef`、`modport`、`isGeneric`、`getDeclaredRange()`、`getConnection()` |
| パラメータ | `InstanceBodySymbol::getParameters()`。`ParameterSymbolBase::isLocalParam()`、`isPortParam()`。`ParameterSymbol::getValue()`、`isOverridden()`。`TypeParameterSymbol::targetType`、`getTypeAlias()`、`isOverridden()`。`DefParamSymbol::getTarget()`、`getValue()` |
| 型 | `Type::getCanonicalType()`、`getBitWidth()`、`hasFixedRange()`、`getFixedRange()`、`isPackedArray()`、`isUnpackedArray()`、`isSigned()`、`isFourState()`。`PackedArrayType::elementType`、`range`。`FixedSizeUnpackedArrayType::elementType`、`range`。`ScalarType::scalarKind`。`PredefinedIntegerType::integerKind`。`TypeAliasType`。`ConstantRange::left`、`right` |
| caching | `CompilationFlags::DisableInstanceCaching` |

テストデザインを pyslang 12.2.0（slang 12.2.0 の Python バインディング）でエラボレーションして、次のことを確かめました。ピンはそれより後の master のコミットなので、M1 でピンの版で確かめ直します。

- 上の表の期待値は、instance caching のありとなしの両方ですべて成り立ちます。
- `defparam` で値を決めたパラメータ（`u_dp.WIDTH`）では、値は 4 なのに `isOverridden()` が false です。そこでビルダーは `defparam` によるオーバーライドを `DefParamSymbol::getTarget()` から見つけます。モデルがフラグ 1 つではなく「どの方法でオーバーライドされたか」を持つのは、このためです。
- `input [31:16] a_implicit` の暗黙のネットは、型が `logic[31:16]` のネットです。
- generate ブロック内のパスは `tb.gen[1].u_g` の形です。
- slang は出力ポートの接続を代入の式で表します。high connection はその左辺です。
- slang は `pk_td` の型を別名なしの `logic[3:0][7:0]` と表示します。そこでモデルは、別名の名前を要素の型から取ります。
- `u_core` 以外のインスタンスは、わざとポートを接続していないので、slang が警告を出します（`-Wunconnected-input-port`、`-Wunconnected-output-port`）。テストでは標準出力だけを比べます。

未確認：非 ANSI のポート、明示的なポート式、連結ポート、interface ポート、インスタンス配列（M1 で追加するケース）。

## Python ライブラリ（M3）

置き場所は `python/kirimasim/introspect/` を提案します。Python 3.10 以降（リポジトリの要件と同じ）。`pip` 向けにパッケージにするか、どうするかは、ビルドバックエンドが新しいツールになるので、M3 の提案書で決めます。kirimasim の実行ファイルは、引数で渡すか `PATH` から探します。

```python
from kirimasim import introspect as ki

design = ki.elaborate(["core.sv", "tb.sv"], top="tb")
core = design.instance("tb.u_core")
for port in core.ports:
    print(port.name, port.direction, port.size, port.packed)  # din input 16 [(31, 16)]
print(core.parameters["WIDTH"].value, core.parameters["LP"].local)  # 16 True

design = ki.load("saved.json")  # read JSON written earlier by kirimasim inspect

# elaborate only when core.sv, tb.sv, the arguments or kirimasim changed (M1b)
design = ki.open(["core.sv", "tb.sv"], args=["--top=tb"], cache="design.json")
```

下の層は 37 章の名前を使うので、VPI の形のインターフェース向けに書いたスクリプトを 1 呼び出しずつ対応させて移せます。

```python
h = design.handle_by_name("tb.u_core")
for p in design.iterate("vpiPort", h):
    print(design.get("vpiName", p), design.get("vpiSize", p))
```

## 設計と検証のための追加のマイルストーン

それぞれ、別に提案と承認が要ります。この計画には、なぜ欲しいのかと、何の上に作るのかを記録します。どれも同じモデルの見え方なので、独自に意味を決めるものはありません（決定事項 2）。また、どれもスキーマにフィールドを足すだけで、既存のフィールドは変えません。

### M5：型の詳細、パッケージ、内部の信号

- packed の構造体と共用体のメンバーを、ビットオフセットと幅とともに出します（`FieldSymbol::bitOffset`）。unpacked のものは型とともに出します。
- 列挙型のリテラルを、値とともに出します（`EnumType`、`EnumValueSymbol::getValue()`）。
- パッケージ：パラメータ、localparam、typedef（`Compilation::getPackages()`）。スクリプトが `XLEN` のような構成の値を書き写さずに、RTL が使うパッケージから読めます。
- interface：modport と、各 modport ポートの方向（`ModportSymbol`、`ModportPortSymbol::direction`）。
- インスタンスの中で宣言したネットと変数（ポートだけでなく。`--what=signals`）。ポートと同じ型の情報を出します。

使い道：波形やログでバスやステートマシンをデコードする、構造体やレジスタの配置を仕様と照合する、`force`・VPI のプローブ・`bind` の対象にする内部信号の完全な名前と幅を調べる。

### M6：デザインの比較と、パラメータの組の一覧

- 保存した 2 つのデータベース（M1b）の `diff`：インスタンスの追加と削除、ポートの追加・削除・方向・種類・範囲・型の変化、実効値の変わったパラメータ。テキストと JSON の両方で、違いごとに両側の値を出します。
- 定義ごとに、実効的なパラメータ値の異なる組と、それぞれの組を使うインスタンス。
- kirimasim には C++ の JSON の読み込みがないので、Python ライブラリで実装します（`python3 -m kirimasim.introspect diff a.json b.json`）。違いがあるときに終了コードを変えるかどうかは、M6 の提案書で決めます。

使い道：2 回の RTL の受け取りの間でブロックのインターフェースが変わっていないことを CI で確かめる、同じデザインの 2 つの構成（`-D` の値やトップの違い）を比べる、検証計画で網羅すべきパラメータの組を一覧にする。

### M7：ポートをまたぐ接続と、接続の報告

- 任意のポートから、high connection をたどって上へ、low connection をたどって下へ接続を追い、各段のビット範囲とともに階層名の連鎖を出します。連鎖は単純な名前と定数のビット選択・部分選択をたどり、それ以外の式（連結、演算子、関数呼び出し）で止まって、どこでなぜ止まったかを示します。
- インスタンスごとに、未接続のポートと、ポートと幅の違う接続の報告を出します。これはスクリプト向けのデータです。診断は slang の警告のままで、ここでそれを緩めたり繰り返したりはしません。

使い道：SoC のトップの結合の確認、トップのピンがどこまで届くかの確認、プローブや `bind` に使う正しい階層パスを選ぶ。モジュール内のドライバとロードは引き続き対象外です。

### M8：Python での生成と波形のデコード

- M3 と M5 の上に作る、Python パッケージの例のスクリプト：実効パラメータ付きのモジュールのインスタンス化のひな形、モジュールのポートに合わせた SystemVerilog の interface、チェッカーの `bind` のひな形、cocotb のテストのひな形。どれもテキストを書くだけで、シミュレータはこれらを知りません。そのため「ライブラリを特別扱いしない」には触れません。
- kirimasim が書いた VCD ファイルを、モデルを使ってデコードする：信号ごとの列挙型の名前、構造体のフィールド、宣言した範囲。VCD は Python の標準ライブラリで読めるので、まず VCD から始めます。FST には読み込みのライブラリが要り、新しい依存になります。

この計画のために書いた小さなデザインを pyslang 12.2.0 で確かめました。packed 構造体のフィールドは、幅 4、1、3 に対してビットオフセット 4、3、0 を返します。列挙型のリテラルは値を返します。パッケージのパラメータは値として読めます。内部の変数は型と幅を返します。`bind` で作ったインスタンスは、対象の下の階層に現れます。`InstanceFlags::FromBind` と `DefinitionSymbol::sourceLibrary` は pyslang が公開していないので、ピン留めしたヘッダーでだけ確かめました。

## それより前のフェーズでの準備

P8 に必要なもののうち、P4〜P7 が関係する部分を作っている間に済ませた方が安いものがあります。アイランドを融合しても完全な名前の表、Ibex と CVA6 でのフロントエンドの時間、P5 との静的 VPI オブジェクトの分担、SIR・VPI・照会で共有する 1 回のエラボレーション、`cbEndOfCompile`、VPI でのパラメータの値、`lib-create` のインターフェース、コンパイルしたモデルのディレクトリでの保存するデータベースです。フェーズごとに [P8 に向けた P4〜P7 の準備](p8-preparation.ja.md)で提案しています。

## この計画に必要な承認

1. この計画と、README のフェーズ表の P8 の行。
2. `CLAUDE.md` の依存の表への新しいライブラリ `introspect` の追加（slang に依存し、`driver` が使う）。
3. CLI.md への `inspect` コマンドの追加（M1）。
4. 新しい仕様書 `docs/spec/INTROSPECTION_SPEC.md` とその日本語版：モデル、slang からの対応、JSON スキーマ（M1）。
5. 静的オブジェクトのための VPI_SPEC の改訂と、M2 と P5 の分担（M2）。
6. Python パッケージの置き場所と、パッケージ化のツール（M3）。
7. 保存するデータベース：指紋、`-o` オプション、CLI.md と INTROSPECTION_SPEC の `database` ヘッダー、測定の結果として必要になる形式の変更（M1b）。
8. 新しい依存やツール：参照としての Surelog/UHDM、M1b の圧縮やデータベースのライブラリ、M8 の FST の読み込み。
9. M5〜M8 のそれぞれ（それぞれの提案書で）。

## Claude Code への最初の依頼

```text
Write the proposal for P8 M1 only; do not implement.
Read docs/notes/p8-design-introspection-plan.md first.
Create docs/notes/p8-m1-proposal.md (English, main) and .ja.md with:
- the model's C++ types (no slang types in them) and the builder's walk over
  InstanceSymbol, with the slang members it uses, checked in the pinned headers;
- the draft of docs/spec/INTROSPECTION_SPEC.md and the CLI.md amendment for
  `kirimasim inspect`;
- the JSON schema kirimasim.introspect/1 with its stability rules;
- the test design and expected-value table of the plan, each row with the
  clause of IEEE 1800-2023, plus the further cases the plan lists;
- how the cases marked "not confirmed" in the plan are checked;
- the change to CLAUDE.md's dependency table.
Do not read GPL or LGPL source code. Do not use output of commercial tools.
Stop and wait for a person's approval when the proposal is written.
```
