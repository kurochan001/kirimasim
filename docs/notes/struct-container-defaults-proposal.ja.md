# 構造体のコンテナとメンバの既定値 — 提案

[English](struct-container-defaults-proposal.md) · 英語版が正本です。この日本語版は英語版に従い、両者が異なるときは英語版が優先します。

日付：2026-12-12。基準 `c6069a43`。状態：**2026-12-12 に承認**、5 項目ともおすすめのとおり。issue #203：メンバの既定値（7.2.2）を持つアンパック構造体を要素とするキュー、動的配列、連想配列は、フロントエンドで拒否される。UVM 1800.2-2020.3.2 はそれを要る。[P5.1 の設計](p5-struct-containers-proposal.ja.md)はメンバの既定値を未対応に残した。保守者は設計 A を選んだ：メンバのコンテナはそれぞれ、そのメンバの既定値を自分の要素の既定値として持ち、値を与えずに要素を作るところと、無い要素を読むところは、どれもそこから取る。このノートは、既定値を置く場所、それを使う経路、最初のスライス、SIR_SPEC の変更を出す。

## コードから分かること

- **フロント。** `structContainerSlots` と `structContainerFrameVars`（`src/front/lower_struct.cpp`）、およびクラスを下ろすところの構造体のコンテナの分岐（`src/front/lower_class.cpp`）は、`hasMemberDefaults` が成り立つとき「container of unpacked structures with member defaults」を報告する。メンバのコンテナの型は `wrapLevels`（`src/front/lower_container.cpp`）から来る。その呼び出し元は 6 つ：上の 3 つ、`ref` 仮引数（`src/front/lower_sub.cpp`）、仮想スロットの引数（`lower_class.cpp`）、`%p` のレイアウト（`lower_pattern.cpp`）。後の 3 つは既定値を調べない：UVM の `order(ref uvm_reg_bus_op q[$])` の仮引数は既定値の無い行を得て、その実引数は拒否される。
- `structLeaves`（`src/front/lower.cpp`）は、メンバの宣言が値を与える葉にすでに印を付ける（`Leaf::initialized`）。スロットとフレームの変数はその印で、そうした葉に `--init-values` を効かせない。slang の `UnpackedStructType::getDefaultValue` は各メンバに畳み込んだ初期化子を与え、`assignAggregate` は `?:` の合わせ（11.4.11）のためにその値をすでに葉に平らにしている。
- **カーネル。** ヒープのレイアウトの各ワードは `initial` の値を持つ（`HeapWord`、`src/kernel/include/kirimasim/kernel/heap.h`）。`Heap::defaults` はそこから埋め、それが、`Heap::clone` がコピーした先頭の後のセルに与えるもの（`new[n]`、`new[n](a)`）、`Heap::readCell` がセルの無いときに与えるもの（`Heap::read` を通した範囲外の読み出し、VM の `associativeCell` の新しい連想エントリ）、`Heap::pop` が空のキューで与えるものである。`Heap::addLayout` は、ワードのマスクに収まる整数か実数の `initial` を受け付け、文字列、オブジェクト、event、入れ子のコンテナのワードの 0 でない値を拒み、2 つのレイアウトが等価かを決めるとき `initial` を数える。`Heap::copy` と `Heap::construct` はその等価を求める。C ABI はすでにそれを運ぶ（`kirima_heap_word.initial`、`container_abi.cpp`）。
- **ヒープの計画。** `HeapPlan::compile`（`src/vm/heap_plan.cpp`）は、コンテナの行ごとのレイアウトを `words` で作り、`words` は `initial` を値の型だけから決める：4 値なら x、それ以外は 0。
- **VM。** 4 つのところが、レイアウトのものでなく値の型の既定値（`fillDefault`）を使う：無い、またはキーに X のある連想エントリの読み出し（`associativeAccess`）、受け手が無い親であるコンテナ命令（`executeContainer` の受け手が null の分岐。pop の結果をそこで与える）、null の要素参照を通したロード（`executeHeapRef`）、`randomizeObject` が伸ばす `rand` のキュー。`--init-values` が `x` 以外のとき、`container.new` は、どの行でも `Heap::construct` に新しい 4 値のワードを置き換えさせる（`freshHeapWord`）。
- **生成コード。** なし：ヒープの値に触れるプロセスは tier 1 に残る（CODEGEN_SPEC の `heap-value`）。

## 値なしに要素を作る経路、読む経路

| 経路 | 規則 | 今日 | 使う既定値 |
| --- | --- | --- | --- |
| `d = new[n]` と、`new[n](a)` の埋め | 7.5.1 | `lowerAssignment` → メンバごとに 1 つの `container.new` → `Heap::construct` | レイアウト |
| ほかのメンバを通した書き込みが作る連想エントリ | 7.8.7 | `storagePlace` → 兄弟ごとの `assoc.cell` → `associativeCell` | レイアウト |
| インクリメントや複合代入が作るエントリ | 7.8.7 | `allocateEntry` → `assoc.cell` | レイアウト |
| キューや動的配列の無効な添字 | 7.4.5、7.10.1 | `loadStorage`、`loadPlace` → `container.read` → `Heap::read` | レイアウト |
| 空のキューの `pop_front` と `pop_back` | 7.10.2.4、7.10.2.5 | `structContainerPop`、`lowerStructQueueMethod` → `Heap::pop` | レイアウト |
| 無い、またはキーに X のある連想エントリ | 7.8.6 | `container.read` → `associativeAccess` | 値の型 |
| 無い親を通した pop | 7.4.5 | `executeContainer` の受け手が null の分岐 | 値の型 |
| null の要素参照を通したロード | 7.4.5 | `executeHeapRef`。メンバはまだそうした参照を持たない | 値の型 |
| `randomize` が伸ばす `rand` のキュー | 18.4 | `randomizeObject`。構造体のコンテナは `rand` にならない | 値の型 |

構造体全体の `push_back`、`push_front`、`insert`、要素全体の書き込み（キューの大きさの位置への書き込みは末尾に足す）、コンテナ全体の代入、コピー、代入パターン、ロケータの結果は、どれも与えた値を運ぶ（`push_back` は 7.10.2.7）。既定値は関わらない。

## 既定値を置く場所

- **(a) コンテナの行に置く（おすすめ）。** `sir::TypeEntry` に `ConstId elementDefault`（無いときは `kNone`）を足す。要素がコンテナでない動的配列、キュー、連想配列の行に置く。ヒープの計画がそれをレイアウトの `initial` に入れるので、上のカーネルの経路はどれも、カーネルを変えずにそれを取る。上限と同じく、入れ子のコンテナ、コピー、スナップショット、`ref` の束縛に行とともに付いていく。行はすでに定数を持っている（`EnumItem::value`）。
- (b) カーネルのレイアウトだけに置く：ヒープの計画は SIR しか読まないので、どのみち SIR がどこかで言わなければならない。
- (c) スロット、フレームの変数、クラスのフィールドに置く：入れ子のコンテナの内側のものは、カーネルが内側の行から、届く宣言なしに作る。また `ref` 仮引数の行は実引数のものと合わなければならない。

メンバの既定値は定数式なので（7.2.2）、定数で足りる。行の決まり：

- **持つとき。** `Leaf::initialized` の葉で、要素が持つものを変えるときだけ持つ：値が型自身の既定値（表 7-1）と違うとき、または葉が 4 値のとき。4 値の型自身の既定値は `--init-values` が置き換え、宣言した既定値は置き換えない（CLI.md 2.2）。だからハンドルのメンバ（その定数は null しかない）、`""`、UVM の 2 値の `data = 0` は何も持たず、最後のものは今日の行をそのまま保つ。
- **同一性と等価。** フロントは定数を共有しないので、行は既定値の値で共有する：`containerRow`、`associativeRow`、`unboundedContainerType`、`sequenceBufferType` がそれを比べる。`sir::equivalentValueTypes` は、`fixedRow` を比べるのと同じく、どの段でもそれを比べる（上限は今までどおり数えない）。これは、レイアウトの等価に `initial` を数えるカーネルと合う。だからフロントがメンバの要素のために作る行は、どれもメンバの行から作る：`structLocator`（`src/front/lower_array.cpp`）のメンバごとのバッファは、今日は素の要素の型の `sequenceBufferType` から来るので、そのままではメンバのコンテナへの `container.copy` が、検査器か、`InvalidHandle` を返す `Heap::copy` に拒まれる。もう一つの案、上限と同じく既定値を無視する等価は、`Heap::addLayout` の変更を要り、作り損ねた行を黙った違いにする。おすすめしない。
- **検査器。** `checkOwnData` は、この 3 つの種類にだけこのフィールドを許す。定数があり、行の要素の値の型とちょうど同じ型を持ち、整数、real、shortreal のどれかで、要素が 4 値でなければ型自身の既定値でないこと。
- **テキストと形式。** 診断のテキストは行に ` default=<定数>` を足す。形式 1 は省略できるフィールド `elementDefault` を得て、あるときだけ書く。だから既存の文書はバイトが変わらず、それを知らない読み手はそれを持つ文書を拒む（SIR_SPEC 1。5.11 のフィールドと同じ）。`docs/spec/sir-v1-contract.txt` はそれに `?` を付ける。種類の札を持つ記録の省略できるフィールドは初めてである（下の確かめていないこと）。

## 層ごとのひとところ

- **フロント：** `structLeaves` が、各葉に `initialized` とともにその既定値を与える。値は slang の構造体の既定値（`assignAggregate` が平らにする値）から取る。`wrapLevels` は葉を受け取るので、6 つの呼び出し元がどれも同じ行を作る。3 つの拒否は消える。
- **ヒープの計画：** `words` が、`HeapPlan::compile` の要素のワードに行の定数を取る。
- **VM：** ヒープの型の要素の既定値をそのレイアウトから与える関数を 1 つ置く（セルの無い `Heap::readCell`。連想のセルではキーのワードの後の要素のワード）。上の値の型の 4 か所はそれを使う。既定値を持つ行では、`container.new` は `--init-values` のワードを渡さない。

## 最初のスライス

カーネルのレイアウトが持てる葉の型すべて：2 値と 4 値の整数（packed の値と列挙型を含む）、real、shortreal。キュー、動的配列、連想配列とその入れ子で、モジュールの変数、automatic の変数、クラスのプロパティ、引数として持つもの。issue の例は、宣言が下りればすぐ通る。それが作る要素はどれも与えた値を持つからである。既定値そのものは下の行列が試す。

その後も未対応として診断するもの：`""` 以外の文字列のメンバの既定値。レイアウトの中のそのワードは文字列を持てない（後のスライスで、`Heap::addLayout` と文字列の根を変える）。unpacked の配列か動的コンテナであるメンバの既定値（配列のメンバはこれらのコンテナでもともと未対応で、SIR には空でないコンテナの定数が無い）。slang が定数に畳み込んでいないメンバの初期化子。その既定値は黙って型自身のものに戻ってしまうからである。7.9.11 の利用者の既定値（`'{default: ...}`）は別もので、未対応のまま。

## クラスのプロパティ

- メンバの既定値を持つ構造体のコンテナのプロパティは、同じ変更で覆われる：そのフィールドの型は `wrapLevels` から来て、コンテナは空から始まる。
- `lower_class.cpp` の 2 つ目の拒否は、配列でなく、1 つの構造体のプロパティに対するものである（「class property of a structure with member defaults」）。構造体の配列のプロパティは、その直前で既定値によらず拒否される。この場合はコンテナを持たない：オブジェクトを作るときに既定値を入れる必要がある。`beginClassConstructor` が、初期化子の無いプロパティに、スロットとフレームが使うのと同じ `memberDefaults` を呼び、既定値を持つ葉に `object.init` を出す。それらの葉には、`src/sir/classes.cpp` の構築の検査が求めるとおり `hasInitializer` を付ける。行列の行を添えた別のコミットにすることをすすめる。

## SIR_SPEC の変更

**1.** 4.2 の「アンパック構造体を要素とする動的なコンテナ」の項の終わりに：

> **メンバの既定値（<日付> 承認、[提案](../notes/struct-container-defaults-proposal.ja.md)）：**
> 既定値（7.2.2）を持つメンバ、または既定値を持つメンバの中にあるメンバの
> コンテナは、その既定値を、どの入れ子でも最内の行の要素の既定値（4.3）と
> して持つ。コンテナが値を与えずに作る要素はそれを取る：`new[n]` と
> `new[n](a)` の埋め（7.5.1）、選択を通した書き込みか読み書きが作る連想
> エントリ（7.8.7）。無い要素の読み出しもそれを取る：無効な添字（7.4.5）、
> 無い連想エントリ（7.8.6）、空のキューの pop（7.10.2）。コンテナに書いた値は
> その値を保つ。`""` 以外の文字列のメンバの既定値は未対応のまま。

**2.** 4.3 の表の後に項を 1 つ：

> - **要素の既定値（<日付> 承認）：** 要素がコンテナでない動的配列、キュー、
>   連想配列の行は、要素の既定値を持てる。要素の値の型の、整数、real か
>   shortreal の定数で、新しい要素と無い要素が、型の既定値の代わりに取る
>   （4.2）。要素を変えるときだけ持つ：型の既定値と違うとき、または要素が
>   4 値のとき。`--init-values` は宣言した既定値を置き換えないからである。
>   2 つの行は既定値が等しいときだけ同じで、等価な要素の型（5.8）はどの段でも
>   既定値が等しい。形式 1 では省略できるフィールド `elementDefault` として
>   持つ（1 節）。テキストの形は ` default=<定数>` と書く。

**3.** VALUE_SEMANTICS 3.11 の無効な添字の項の終わりに：「要素が unpacked の構造体なら、既定値（7.2.2）を持つメンバはその既定値として読める（表 7-1）。」

## テスト

- 生成する行列 `tools/gen_struct_container_default_matrix.py`（VERSION 1）を `tests/suite/containers/` に：コンテナ（キュー、動的配列、`int` と `string` で引く連想配列、連想配列の連想配列）× 操作（`new[n]`、伸ばす `new[n](a)` と縮める `new[n](a)`、無効な添字の読み出しを全体とメンバで、空のキューの pop、無い連想エントリの読み出しを全体とメンバで、7.8.7 の例のとおりエントリを作るメンバの書き込み、無いエントリへの `++` と `+=`、delete の後の新しいエントリ、コンテナ全体のコピー、値を保つ対照としての push、insert、全体の書き込み）× 置き場所（モジュールの変数、タスクの automatic の変数、クラスのプロパティ）。加えて、操作をする関数と仮想メソッドの `ref` 仮引数にコンテナを渡すもの（UVM の形）。1 つの構造体がメンバの型をすべて持つ：既定値を持つ 2 値のメンバ、既定値に x と z のビットがある 4 値のメンバ、既定値の無い 4 値のメンバ、列挙型、内側の既定値を持つ入れ子の構造体と外側の初期化子がそれを上書きするもの、real のメンバ（連想配列には入れない。要素が real になれない）、既定値の無いクラスのハンドルと文字列。
- `:args: --init-values=zero` の行：既定値の無い 4 値のメンバは `new[n]` の要素で 0 と読め、宣言した既定値はその値を保ち、無効な読み出しは今までどおり表 7-1 を返す（CLI.md 2.2）。
- 期待する出力は 7.2.2、7.4.5、7.5.1、7.8.6、7.8.7、7.10.2、表 7-1 から書き、kirimasim の出力からは書かない。無い読み出しの警告は `:expected_stderr_regex:` で確かめる。単体テストは、検査器の決まり、テキストと形式 1 の往復、ヒープの計画の `initial`、手で作った SIR での `associativeAccess` を覆う。
- `tools/mutants.py` の誤り：`HeapPlan::compile` が、行の既定値なしに要素のワードを作る。`new[n]`、pop、無効な読み出し、新しいエントリの行が捕まえる。
- 既存の期待値は変わらない：拒否を期待するテストは無く、既存の行は既定値を得ない。

## もう一つのエージェントとの重なり

読んだとき、もう一つのエージェントの 2 つの作業コピー（一つは `main` の `c6069a43`、一つはすでに `main` にある `da750929`）には、コミットしていない変更が無かった。`src/vm/vm.cpp` と `src/kernel/heap.cpp` に触れる `main` の最近の 5 コミット（`f43e934e` から `c6069a43`）は、ヒープの追跡と根の再利用である：`Heap::addLayout` の型付きワードの索引、印付け、VM の `collectRoots` と `rootWords`。`design.h` と `types.cpp` は 2026-12-11 に範囲の伝播のために変わった（`b91a7117`）が、別の関数である。最初のスライスは `heap.cpp` を変えない。`vm.cpp` では `associativeAccess`、`executeContainer`、`executeHeapRef`、`randomizeObject` に触れ、根のコードからは離れている。

おすすめの順、目的ごとに 1 コミット：(1) 今、SIR のフィールドと、検査器、テキストの形、等価、契約、単体テスト、仕様の文。(2) Codex の `vm.cpp` と `heap.cpp` の作業が `main` に入った後、フィールドを読むヒープの計画と VM を、手で作った SIR で試して。(3) フィールドを作るフロントを、行列、誤り、CHANGELOG の 1 行とともに。(4) 構造体のクラスのプロパティ。(5) 後で、`heap.cpp` を変える文字列の既定値を、Codex の追跡の作業の後に。

## 確かめていないこと

- 7.5.1 の「型の既定値」がメンバの既定値を含むか。表 7-1 は無いエントリにそれを与え、7.8.7 の例は新しい連想エントリにそれを与える。issue は 7.5.1 を同じく読む。Icarus Verilog 13.0 と Verilator で `new[n]` の行を走らせれば、ほかがどう読むかが分かる（参考としてだけ）。
- slang がメンバの初期化子をいつも定数に畳み込むか：`UnpackedStructType::getDefaultValue` は、定数が無いと型の既定値に戻る。既定値にパラメータと定数関数を使う単体テストで分かる。
- UVM 2020.3.2 のソースはこの機械に無い。issue は `data = 0` と言う。2020.3.1 では `uvm_reg_data_t` は 2 値の `bit [63:0]` で、`uvm_reg_map::do_bus_access` は `accesses` を `policy.order` に渡し、その仮引数は `ref uvm_reg_bus_op q[$]` である。2020.3.2 が両方を保つかは、その `uvm_reg_map.svh` と `uvm_reg_model.svh` を読んで確かめる。
- 形式 1 の書き手と `tests/tools/check_sir_schema_drift.py` が、種類の札を持つ `typeEntry` の省略できるフィールドを、札の無い記録のものと同じく扱うか。往復の単体テストで分かる。
- `executeHeapRef` がロードする null のヒープ参照が、どれもレイアウトを持つか。持たないなら、その経路は値の型の既定値のままになる。最初のスライスの構文はそこに届かない。
- キューの大きさの位置へのメンバの書き込み `q[q.size()].m = v` は、今日は何も足さない（`container.cell` はそこでセルを与えない）。一方 7.10.1 は `Q[$+1]` への書き込みを正しいとする。そうした書き込みが、ほかのメンバが既定値を取る要素を足すべきかは、別の issue の問いである。

## 変えるもの

- SIR_SPEC 4.2 と 4.3、VALUE_SEMANTICS 3.11 を両方の言語で。`docs/spec/sir-v1-contract.txt`。
- `src/sir`（`design.h`、`records.def`、`verify.cpp`、`types.cpp`、`text.cpp`）、`src/vm`（`heap_plan.cpp`、`vm.cpp`）、`src/front`（`lower.cpp`、`lowerer.h`、`lower_struct.cpp`、`lower_container.cpp`、`lower_array.cpp`、`lower_class.cpp`、`lower_sub.cpp`、`lower_pattern.cpp`）。`src/kernel`、`src/codegen`、C ABI は変えない。
- 新しいテスト、生成器、誤り。CHANGELOG。

## このノートが求める承認

1. 設計 A：既定値をコンテナの行に置き、要素を変えるときだけ持ち、行の同一性と等価に含める（おすすめ）。
2. SIR_SPEC 4.2 と 4.3、VALUE_SEMANTICS 3.11 の変更を両方の言語で（おすすめ）。
3. 最初のスライス。空でない文字列の既定値は後で（おすすめ）。
4. 1 つの構造体のクラスのプロパティを別のコミットで（おすすめ）。
5. 行列、誤り、コミットの順（おすすめ）。
