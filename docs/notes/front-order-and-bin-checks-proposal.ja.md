# パッケージの順序とカバーグループ式をフロントで調べる — 提案

[English](front-order-and-bin-checks-proposal.md) · 英語版が正本です。この日本語版は英語版に従い、両者が異なるときは英語版が優先します。

日付：2026-12-16。基準 `6b76b061`（work/pin4、slang のピン `kirimasim-ee345d42-4`）。状態：**2026-12-16 に承認**。保守者の、おすすめへの包括的な承認による。

テストリポジトリのテストのうち 3 つは 26.3 により、1 つは 19.5 により違法であり、kirimasim は 4 つとも受け付けている：`ch26/test_illegal_package_imported_before_compiled`、`ch3/test_illegal_package_scoped_name_precedes_package`、`ch3/test_illegal_package_import_precedes_package`、`ch19/test_illegal_cg_outer_constant`。slang はこれらを意図して受け付ける。上流は任意の順のパッケージを受け付け（単体テスト「Package ordering dependency」、GH #1424 と #1449、および「Cross-CU package import」）、ビンの値の定数の検査を `25702b81` で外した（issue 1201 と 1520）。フォークのパッチはその決定を覆すことになるので、slang の台帳は変えない。CLAUDE.md は構文の意味を `front` で決め、既定で違法な入力を拒否するので、`front` が両方の規則を自分で調べる。

## 1. パッケージはそれへの参照より前にコンパイルされる（26.3、3.12）

**規則。** 3.12 はコンパイルの順序を定めないが、例外が 2 つある：コンパイル単位の境界と、26.3 である。26.3 は、パッケージを、それをインポートするスコープより前にコンパイルすることを求める。26.3 はパッケージを使う 2 つの方法として、`::` による参照とインポートを挙げる。kirimasim のコンパイルの順序は、コマンドラインの順のファイル、次に各ファイルの中の位置である。これは `--single-unit` があってもなくても同じである（CLI.md 2）。`` `include `` が持ち込むテキストは、その指令の位置を取る。マクロのテキストは、診断がそれを報告する位置、つまりマクロの使用の位置を取る。

**拒否するもの。** パッケージがその順序で後に来るとき、次の 3 種類の参照を拒否する：

- インポートの項目（`import p::x;`、`import p::*;`。モジュールのヘッダやコンパイル単位自身のスコープにあるものも）
- エクスポートの項目（`export p::x;`）
- スコープ付きの名前 `p::name`（別のパッケージの中のものも）

これは、同じファイルの下で宣言されるパッケージと、使うファイルより後に並ぶファイルにあるパッケージの両方を含む。

**受け付けるもの。** 次のものは拒否しない：

- パッケージより後の参照
- 組み込みのパッケージ `std`
- `-y` か `--libdir` が見つけるライブラリのファイルのパッケージ。これは順序の中に位置を持たない

`::` の前の名前を、設計のあるクラス、typedef、カバーグループ、型パラメータも持つときは、それも調べない。slang の探索はその名前のパッケージより先にそうした型を取るので、どちらを指すかをこの検査は推測しない。

**ひとつの場所。** `CompilationOrder`（`src/front/compilation_order.cpp`）が、あるソースの位置が別の位置より前かを決める。同じファイルの `checkPackageReferences` が構文木の中の参照をすべて見つけ、それぞれを `CompilationOrder` に尋ねる。`checkElaboratedDeclarations` がそれを呼ぶので、`kirimasim parse`、実行、`--dump-sir`、`lib-create` はどれもそこを通る。

**診断。** エラーは参照のパッケージ名の位置に出し、宣言の位置に注記を付ける：

`<file>:<line>:<col>: error: package 'p' is referenced before it is compiled: its declaration comes later in the order of compilation (IEEE 1800-2023 26.3, 3.12)`

**slang が受け付けて、これが拒否するもの。** パッケージをその宣言より前に参照する設計のすべて。同じファイルでもファイルをまたいでも、`--single-unit` の有無によらない。比較として、Icarus Verilog 14.0（devel）は 3 つのテストを参照の位置の構文エラーとして拒否し、Verilator 5.054 は受け付ける。

**オプション。** 無し。ファイルの並びが逆になっている利用者は、パッケージのファイルを先に置く。必要になれば後でオプションを足せる。slang の `--compat` のモードはこれを扱わない。

## 2. カバーグループ式が読めるもの（19.5）

**規則。** 19.5 は、`covergroup_expression` の中の変数として次の 3 種類だけを許す：

- 定数式（11.2.1）
- 大域定数とインスタンス定数。これらは埋め込まれたカバーグループを囲むクラスのメンバでなければならない（19.4、8.19）
- カバーグループの、`ref` でない引数

ビンの `covergroup_expression` は、その値、範囲、遷移、ビンの配列の大きさ、集合の式、`with` 節である（19.5.1、19.5.1.1、19.5.1.2、19.5.2）。交差のビンでは、`intersect` のリスト、`with` 節、`matches` である（19.6.1）。`sample` の引数は、点とガードでしか使えない（19.8.1）。ガードの `iff` は `expression` であって `covergroup_expression` ではないので、調べないままにする。

**受け付けるもの。** 次のものは読める：

- パラメータ（localparam とパッケージのパラメータを含む）
- 列挙定数と specparam
- `with` 節の反復子（`item` と、交差の点）
- カバーグループ自身の、`ref` でない引数
- 囲むクラスか、それが拡張するクラスの `const` プロパティ
- 定数に畳み込まれるシステム関数の呼び出し。たとえば `$bits(v)`（11.2.1）

階層名も単純な名前と同じ規則に従う。

**拒否するもの。** それ以外の値の名前：

- パッケージ、モジュール、コンパイル単位の `const` 変数
- 囲むクラスの、`const` でないプロパティ
- 別のクラスのプロパティ
- モジュールの変数とネット
- `sample` の引数

19.5 の残りの部分は外す：インスタンス定数を初期化する位置と、副作用の無い関数（共通の解析についての報告を参照）。

**ひとつの場所。** `Lowerer::checkCoverageDeclaration`（`src/front/lower_coverage.cpp`）。これはすでに同じ式に 19.3 の `ref` の規則を当てている。下ろされるカバーグループの宣言はすべてそこを通る。モジュール、インタフェース、クラスのどこにあっても、構築されてもされなくても通り、構築のたびにもまた通る。設計が使わないパッケージのクラスは下ろされないので、そのカバーグループは調べられない。`ref` の規則も同じ範囲にしか届かない。規則を破る宣言は一度だけ報告され、その後レイアウトされない。

**診断。** エラーは名前の位置に出す：

`error: a covergroup expression that reads 'OUTER', which is not a constant expression, a constant of the enclosing class or an argument of the covergroup (19.5)`

`ref` 引数のメッセージ（19.3）はそのまま残す。

**slang が受け付けて、これが拒否するもの。** slang はビンの数と遷移の繰り返し回数しか調べず、そこでも `const` 変数なら何でも受け付ける。値、範囲、遷移、`with`、`intersect` は調べない。例は、パッケージの `const` を読む `bins b = {p::OUTER};` と、モジュールの変数 `lim` を読む `bins b = {[0:lim]};` である。Verilator 5.054 も `ch19/test_illegal_cg_outer_constant` を 19.5 を挙げて拒否する。

**既存の期待値。** `tests/cli` の 3 つの場合が、カバーグループ式でモジュールの変数を読み、未対応の診断を期待している：`run_coverage_bin_forms.py` の `bins s = arr;`、`run_coverage_cross_forms.py` の `bins s = xy with (cx > q.size());` と `bins s = CrossQueueType'(q);`。この規則のもとでは、どれも変数の位置での 19.5 のエラーである。それらを変えることは既存の期待値の変更であり、別の承認を要する（CLAUDE.md）。そのため、この節の実装はその判断を待つ。

**オプション。** 無し。

## 3. テスト

検査ごとに生成した行列を作り、両方の検査に `tools/mutants.py` の変異を付ける。違法な場合は変更の前に失敗して後に通り、合法な隣接は前でも後でも通る。

- **パッケージの順序**（`tools/gen_package_order_matrix.py`、`tests/suite/hier/package_order_*`）。軸：
  - 参照の種類：インポート、ワイルドカードのインポート、エクスポート、スコープ付きの名前、モジュールのヘッダのインポート
  - 使う側の場所：モジュール、または別のパッケージ
  - パッケージの場所：同じファイルの後、または後のファイル
  - コンパイル単位：ファイルごと、または `:compilation_unit: single`

  合法な隣接：同じファイルの前にあるパッケージ、前のファイルにあるパッケージ、自分より後で宣言されるパッケージに使われるパッケージ、`std::`。
- **カバーグループ式**（`tools/gen_covergroup_expression_variable_matrix.py`、`tests/suite/proc/covergroup_variable_*`）。軸：
  - 場所：ビンの値、範囲の境界、ビンの配列の大きさ、遷移、`with` 節、交差の `intersect`
  - 読むもの：
    - 違法：パッケージの `const`、モジュールの変数、モジュールの `const`、`const` でないプロパティ、別のクラスの定数、`sample` の引数
    - 合法：パラメータ、パッケージのパラメータ、列挙定数、クラスの定数、継承したクラスの定数、カバーグループの引数、変数の `$bits`
  - 入れ物：モジュール、またはクラス
