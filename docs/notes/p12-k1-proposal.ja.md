# P12 K1：カバレッジファイルのソース名 — 提案

[English](p12-k1-proposal.md) · 英語版が正本です。この日本語版はそれに従い、食い違うときは英語版が優先します。

日付：2026-12-14。基準 `a3b617a4`（M4 の仕様の commit。コードは `280775f7` と同じ）。状態：**2026-12-14 に承認。** どの問いも推奨のとおりです。 [kirimasim-unr](https://github.com/kurochan001/kirimasim-unr) の要求 K1 です。保守者は 2026-12-14 に、K1 を M4 のコードより前に入れる別の小さな提案とすることに決めました（[P12 M4 の提案](p12-m4-proposal.ja.md#保守者への問い)の問い 3）。カバレッジファイルの読み手が一度で更新できるようにするためです。この文書で `docs/spec/`、コード、試験は変わりません。

**動かしたもの。**

- kirimasim 0.6.1。基準で release プリセットでビルドしました。`--version` はコミット `a3b617a4df1f` と AppleClang 21.0.0 を示し、結果ファイルは slang `1340a98f` を示します。バイナリの SHA-256 は `032f6a6b` で始まります。
- この文書のために作業用ディレクトリで書いた小さな設計（コミットしていません）。2〜4 個のファイル、`-I` のディレクトリ、取り込む側のファイルの隣で見つかるインクルード、文に展開されるマクロ、`cover property` と covergroup、`` `line `` 指令を含みます。ソースのディレクトリ、その下のディレクトリ、`/`、シンボリックリンクの経由で、相対と絶対の引数で、また保存した SIR から動かしました。
- kirimasim-unr の `b9e2bd5`（2026-12-14 の引き継ぎ。コードは `749e2ab`）の読み手。このリポジトリの外の clone から、これらのファイルに対して呼びました。kirimasim-regress は `1ecc11f` で読みました。
- 固定したコミットの slang の `SourceManager`。ファイルの名前の付け方を読みました（slang は MIT ライセンスです）。

時間は測っていません。IEEE 1800 の文は引用していません。

## 要約

- **K1 に要るもの。** カバレッジファイルの行は、どれも `source` を [番号, 行, 列] で示します。番号が指す表はファイルにありません。読み手は行がどのファイルにあるかを知ることができず、番号は設計の内容と、選んだコードカバレッジによって変わります。
- **推奨。**
  - すべてのカバレッジファイルに配列 `sources` を置きます。設計のソース名の表の各項目の名前を、番号の順に並べたものです。
  - 名前は根からの相対で書きます。根は既定では実行の作業ディレクトリで、新しいオプション `--coverage-root=<dir>` で別のディレクトリにできます。根の外の名前は空文字列にするので、根の外のホストのパスはファイルに入りません。
  - 名前は設計のダイジェストにも、どの点の識別にも入りません。`definitions`、コードの版、スキーマ番号は変わりません。
  - 併合では、すべての入力が同じ表を持つときだけ `sources` を残し、そうでなければ省きます。
  - 番号の決め方を定める案は推奨しません。保存した SIR とダイジェストが変わるうえ、読み手にはやはり名前が要るからです。
- **読み手。** kirimasim-unr は、カバレッジファイルの知らないフィールドを拒みます。これは、読み手は知らないフィールドを無視するという P10 計画の決まりに反します。kirimasim 自身の `tools/merge_coverage.py` も拒みます。kirimasim が `sources` を書く前に、両方が受け付けるようにする必要があります。kirimasim-regress にはまだ読み手がありません。
- **途中で見つけたもの**（K1 の外）：マクロで宣言した covergroup が内部エラー（終了コード 3）になること。`tools/merge_coverage.py` がトグル（`code-2`）のファイルを拒むこと。マクロの中の `cover property` が、マクロのバッファの番号と列 0 を持つこと。

## 1. K1 が求めることと、その理由

kirimasim-unr は、kirimasim への要求の一つとして K1 を挙げています（`docs/development-priorities.ja.md`）。カバレッジファイルにソースの表（番号と、与えられたとおりのパス）を載せるか、番号の決め方を書くことです。その計画のレビュー（指摘 R1）は、テストベンチに宣言の初期値を一つ足すと DUT の番号が 0 から 1 に変わることを測っています。そのためその仕様（IN-04）は、番号を不透明な値として扱います。種類、インスタンス、行、列、コードの行では序数で行を照合し、番号だけが違うときは `SOURCE_FILE_NUMBER_CHANGED` を警告し、番号でしか区別できない二つの行があれば `MAPPING_ERROR`（`DUPLICATE_NAME`）で止めます。

[M4 の提案](p12-m4-proposal.ja.md#5-kirimasim-unr-の-k1-と-k4)の 5 節は、その基準では K1 に答えていないことを確かめ、規則が決めるべき三つのことを挙げました。コマンドラインで与えたとおりの名前はホストの絶対パスになりうること。併合するとき、二台の機械が異なる名前を与えうること。名前はダイジェストの外に置くこと。

## 2. 基準でファイルが持つもの

基準のバイナリで測りました。

1. **どの種類の行も番号を使います。** コードの行（`code.points`、`code.unmeasured`）、機能カバレッジの行（`points`、`unmeasured`）、ディレクティブの行（`directives`）は、どれも `source` を、SIR の `design.sources` への [番号, 行, 列] で示します。カバレッジファイルにも結果ファイルにも表はありません。`--dump-sir` では `sources=[...]` として見えます。
2. **名前は与えたとおりではなく、作業ディレクトリからの相対です。** slang は、シンボリックリンクを解決したうえで、作業ディレクトリからファイルへのパスで各ファイルに名前を付けます（`fs::weakly_canonical` の結果の `fs::proximate`）。プログラムがこれを止めることはできますが、kirimasim は止めていません。
   - ソースのディレクトリから絶対の引数で動かすと `tb/tb3.sv`、`rtl/dut3.sv`、`rtl/inc/tasks.svh` になり、相対の引数と同じ名前でした。
   - 下のディレクトリからは `../tb/tb3.sv`、`/` からは先頭のスラッシュを除いたパス全体（`private/tmp/.../tb3.sv`）でした。
   - ホームディレクトリの外の作業ディレクトリから、その中のファイルを与えると、名前は `../../../../../../../../Users/<user>/Projects/...` でした。名前を書くすべての場所に利用者名が入ります。
   - 結果ファイルの `first_error.file` も同じ名前を使います（親ディレクトリからは `m2/bad.sv`）。`args` はコマンドラインを与えたとおりに写します。
3. **表の順序は設計と選択によって変わります。** 番号は、下げ処理が各バッファで最初に位置を記録した順に付きます。コマンドラインの順序には依りませんでした。ある設計（テストベンチ、DUT、インクルード）では、コードカバレッジなしと `toggle` ではテストベンチ、DUT、インクルードの順、`line` か `branch` ではテストベンチ、インクルード、DUT の順でした。
4. **一つのファイルが複数の番号を持ちえます。** マクロの展開はそれぞれ独立のバッファで、その項目は展開した場所のファイルの名前を持ちます。ある設計では `["tb/tb.sv","rtl/dut.sv","rtl/dut.sv","rtl/dut.sv"]` でした。
   - コードの行は M1 の規則（呼び出し位置）に従い、0 と 1 だけを使いました。
   - マクロの中に書いた `cover property` では、ディレクティブの行の `source` は [1, 5, 0] でした。項目 1 はマクロのバッファで、列 0 はソースのどの列でもありません。
5. **今は、二つの作業ディレクトリから同じファイルができます。** 同じ設計をそのディレクトリと下のディレクトリから動かすと、ダイジェストが同じで、カバレッジファイルはバイト単位で同じでした。名前の表を入れると、これらは異なります。
6. **`` `line `` 指令。** `` `line 40 "gen/orig.v" 0 `` を持つファイルでは、指令より後の分岐の行は行 41 でしたが、表はそのバッファで最初に下げた位置の名前（`ld.sv`）のままでした。項目の名前は、どの位置が先に来るかで決まります。
7. **保存した SIR は名前を保ちます。** ソースのディレクトリで `--dump-sir=1` で保存し、下のディレクトリから読み込んだ設計は、`tb/tb3.sv:4: $finish` と表示しました。保存した実行のディレクトリからの相対の名前です。ダイジェストはソースからの実行と同じでした。
8. **読み手。**
   - kirimasim-unr の読み手は、行と分岐のファイルとトグルのファイルを受け付け、同じファイルに最上位の `sources` を足したものを `sources: 未知の項目です` で拒みました。`code`、その行、機能カバレッジの行でも知らないフィールドを拒みます（`allow_unknown` なしの `require_object`）。一方、結果ファイルは `allow_unknown=True` で読みます。
   - `tools/merge_coverage.py` は `sources` を持つファイルを拒みました（"unexpected or missing fields"）。
   - kirimasim-regress `1ecc11f` の `src` と `tests` には、`kirimasim.coverage/1` の読み手がありません。

## 3. 選択肢

| 問い | 選択肢 | 推奨 |
| --- | --- | --- |
| K1 にどう答えるか | **A**：カバレッジファイルに名前の表を置く。**B**：番号の決め方を定める。**A+B** | A |
| 表をどこに置くか | 最上位（すべての種類の行のため）、`code` の中だけ、結果ファイル | 最上位 |
| 表に何を並べるか | 設計の表のすべての項目を番号の順に、行が使う項目だけ、ファイルごとに一項目（番号を付け直す） | すべての項目 |
| 項目の形 | JSON の文字列、`{"name": ...}` のようなオブジェクト | 文字列 |
| 名前の書き方 | 4 節 | 根からの相対。根の外は空 |
| 表の異なるファイルの併合 | 表を省く、拒む、最初の入力の表を使う | 省く |

**根拠。**

1. **B ではなく A。**
   - 読み手が使える決め方は、下げ処理に依ってはなりません。わかりやすいのは、コマンドラインの順にファイルに番号を付け、続いてインクルードしたファイルを最初に取り込んだ順に付けるものです。
   - これは複数ファイルの設計の SIR とダイジェストを変えるので、それより前に作ったキャッシュや保存した設計は合わなくなります。読み手には、実行だけが知るインクルードのファイルの名前もやはり要ります。
   - 今の決め方（2 節の項目 3）を書くことはできますが、読み手はそれを再現できません。
   - A なら番号は今のままでよく、読み手は名前を比べます。
2. **最上位。** 機能カバレッジとディレクティブの行も、コードの行と同じ番号を使います。`code` の中の表では、それらが漏れます。結果ファイルは併合されず、kirimasim-unr もカバレッジファイルと一緒には読みません。
3. **すべての項目。** 配列の長さは設計の表の長さで、読み手が確かめられます。どの行も番号を付け直さずに済みます。二つの項目が同じファイルを指すことがあります（2 節の項目 4）。番号を付け直すと、すべての行の識別が変わり（`source` はその一部です）、前後に書いたファイルを併合できなくなります。
4. **文字列。** 項目に要るのは名前一つです。内容のハッシュのような、後でファイルごとに加える値は、並行する配列に置けます。そうしたものはここでは提案しません（「今は提案しないもの」）。
5. **表が異なるときは省く。** 一つの設計を二つの作業ディレクトリから動かした実行は、今は併合できます（2 節の項目 5）。拒むとそれができなくなります。最初の入力の表を使うと、結果が入力の順に依ります。

## 4. ホストのパスの書き方

2 節の項目 2 の名前は相対ですが、作業ディレクトリとファイルが別の木にあると、利用者名やホームディレクトリの構成を含みえます。カバレッジファイルは実行よりも広く共有されます。併合され、報告に添えられ、試験のデータとしてコミットされます（kirimasim-unr は、kirimasim が書いたカバレッジファイルを公開の `tests/fixtures` に置いています）。

| 案 | ファイルに書くもの | プロジェクトの外のパスが漏れるか | 既定で役に立つか |
| --- | --- | --- | --- |
| **H1** | 設計の名前そのまま | 木が異なると漏れる | 役に立つ |
| **H2** | 作業ディレクトリからの相対。そこから出る名前は空 | 漏れない | kirimasim をプロジェクトの根で動かすとき |
| **H3** | H2 に加え、`--coverage-root=<dir>` で別の根を選べる | 漏れない | H2 と同じ。各試験を専用のディレクトリで動かす道具でも役に立つ |
| **H4** | `--coverage-root` を与えたときだけ表を書く | 漏れない | 役に立たない |

**推奨：H3。**

- **規則。** 設計の名前を、slang が開くファイルを解決するのと同じく、シンボリックリンクも含めて、実行の作業ディレクトリを基準に解決します。結果が根の下にあれば、根からのパスを、要素の間を `/` で区切り、`.` と `..` の要素なしに書きます。そうでなければ空文字列を書きます。根もシンボリックリンクを解決します。`` `line `` 指令から来る名前も同じ規則に従います。
- **根のオプションが要る理由。** kirimasim-regress は各試験を専用のディレクトリで動かし、その kirimasim のアダプタはすべてのファイルの引数を計画の根を基準に絶対パスにします（その PLAN の「Running」、`run/adapters.py`）。H2 ではその名前がすべて空になります。アダプタはすでに `first_error.file` を試行のディレクトリから計画の根に書き直しているので、`--coverage-root=<計画の根>` を渡すことになります。
- **根の外を空にする理由。** 根は、共有するファイルに何を出してよいかを利用者が示すものです。根の外のライブラリ（例えばインストールした UVM）も番号と行は保ち、読み手はそれが外にあることがわかります。
- **オプションが変えるもの。** `sources` の名前だけです。SIR、ダイジェスト、`--dump-sir`、結果ファイル、メッセージは変えません。kirimasim 自身のメッセージ（例えば `$finish` の場所）は設計の名前のままです。「数えることで設計の出力を変えない」という P12 の決まりは保たれます。
- **パスについての P10 と P12 の決まり。** 「パスはコマンドラインで与えたとおりにだけ現れる」（P10 計画、P12 計画）は、すでに文字どおりではありません。2 節の項目 2 のとおり、名前は作業ディレクトリからの相対です。承認のときに言い直すのがよいでしょう。コマンドラインで与えたパスは `args` に写し、ソースの名前はカバレッジの根からの相対で書く、とします。
- **保存した SIR。** 保存した SIR は、保存した実行の作業ディレクトリからの相対の名前を保ちます（2 節の項目 7）。別のディレクトリで `--load-sir` を使う実行は、それを誤ったディレクトリを基準に解決することになります。そのメッセージもすでにその名前を示しています。この文書は SIR を変えず、この限界を書くことを提案します（問い 5）。

**未確認。**

- macOS 以外の系。slang はそこでも `std::filesystem` を使いますが、動かしていません。ドライブ文字のある系では、別のドライブのパスに相対の形はなく、上の規則では空になります。

## 5. 各種類、版、併合にとっての意味

- **すべての種類。** `sources[i]` は、`points`、`unmeasured`、`directives`、`code.points`、`code.unmeasured` のすべての行について、設計の表の項目 i を指します。今の `line`、`branch`、`toggle`、M4 の `expression`（根の式の始まり）、M5 の FSM の種類に、それぞれの規則なしで当てはまります。
- **マクロの中の位置。** コードの行は M1 の規則（呼び出し位置、インクルードしたファイル）を使うので、その番号はその位置のファイルを指します。機能カバレッジとディレクティブの行にはこの規則がありません。マクロの中に書いた `cover property` は、マクロのバッファの番号と列 0 を持ちます（2 節の項目 4）。表はそのファイルを正しく示しますが、列は示しません。すべての種類に一つの位置の規則を当てるのは別の修正です（問い 4）。
- **版。** 表は、何をどう数えるかを変えません。`definitions` は `functional-1`、コードの版は `code-1`、`code-2`、M4 からは `code-3` のままで、スキーマは `kirimasim.coverage/1` のままです。P10 の決まりのとおり、同じ番号のままフィールドを加えます。
- **識別とダイジェスト。** 名前は、今の ASSERTION_COVERAGE_SPEC のとおり（「ホストのパス……は識別子に含めない」）、設計のダイジェストにもどの点の識別にも入りません。`sources` だけが違う二つのファイルは、同じ点を表します。
- **併合。** すべての入力が `sources` を持ち、項目ごとにすべて等しいとき、出力も持ちます。そうでなければ出力は持たず、`tools/merge_coverage.py` は標準エラー出力でそれを知らせます。これは入力の順に依らず、今できる併合を拒むことはありません。K1 より前に書いた入力は表を持たないので、それを含む併合の出力も持ちません。
- **大きさ。** 設計の表の項目ごとに文字列一つです。Ibex と CVA6 の項目数は**測っていません**。

## 6. 読み手が変えることと、その順序

| 段 | 誰が | 何を |
| --- | --- | --- |
| 1 | 保守者 | この提案を承認する（下の問い） |
| 2 | kirimasim | 仕様の commit。下の文言を ASSERTION_COVERAGE_SPEC、CLI 2.3、TEST_SUITE に英語と日本語で入れ、P10 と P12 の計画のパスの決まりを直す |
| 3 | kirimasim-unr | K1 と M4 のための読み手の更新を一度で行う。最上位の `sources`（文字列）、受け付けるオプションへの `--coverage-root`（IN-02.2）、`code-3` と `expression` のアームを受け付ける。できれば P10 計画のとおりカバレッジファイルの知らないフィールドを無視し、重複したメンバーは引き続き拒む。そのうえで名前で照合する。両方に空でない名前があれば、番号の代わりに `sources[source[0]]` を比べる。IN-04 の警告は表のないファイルにだけ残す。名前で区別できる `DUPLICATE_NAME` を解く |
| 4 | kirimasim | 実装。`src/driver` の書き手、`--coverage-root`、同じ commit での `tools/merge_coverage.py`、試験。SIR、`kernel`、`vm`、`codegen`、PerfCount は変えない |
| 5 | kirimasim | M4 のコード（`code-3`） |
| 6 | kirimasim-regress | カバレッジのアダプタを書くとき、`sources` を読む。計画の根を `--coverage-root` に渡し、空の名前を「根の外」と示す |

段 3 と段 4 を入れ替えてよいのは、kirimasim-unr が先に知らないフィールドを無視するようになった場合だけです。そうでなければ、`sources` を持つ kirimasim のファイルで止まります（2 節の項目 8）。

kirimasim 自身の併合の道具も知らないフィールドを拒みます。併合する側は新しいファイルを書くので、知らないフィールドを無視すると落としてしまい、安全に無視できません。そこでは拒むのが正しく、段 4 で書き手と一緒に更新します。

## 7. 提案する仕様の文

提案する文言は、仕様の正本の言語である英語のまま示します。

### ASSERTION_COVERAGE_SPEC：「Functional file layout and instance identity」の後に新しい節

> ### Source names in the coverage file (P12 K1)
>
> Write the array `sources` after `design`. Entry i is a JSON string naming entry i of the design's source-name table, the index that `source` gives in the rows of `points`, `unmeasured`, `directives` and `code`. List every entry in order; two entries may name the same file, for example when text is expanded from a macro. Resolve the design's name against the working directory of the run, resolving symbolic links as for opened sources, and write it relative to the coverage root (CLI 2.3 `--coverage-root`, by default the working directory, resolved the same way), with `/` between components and no `.` or `..` component. Write the empty string for a name that does not lie under the root. Names enter neither the design digest nor any point identity, and they change neither `definitions` nor the code version. Merging writes `sources` when every input has it and all are equal entry by entry, and otherwise omits it. A saved SIR keeps the names of the run that saved it, so load it from that run's working directory for correct names.

### CLI 2.3：`--coverage=<file>` の後に新しい行

> | `--coverage-root=<dir>` | The directory that the names of `sources` in the coverage file are written relative to (ASSERTION_COVERAGE_SPEC, "Source names in the coverage file"). The default is the working directory of the run. Accepted once, wherever `--coverage` is accepted. A missing directory, a path that is not a directory, an empty value or a second occurrence is an input error (exit 2). It changes only those names: not SIR, the design digest, the result file or any message | P12 K1 |

### TEST_SUITE：「P12 M4 expression matrix」の後に新しい節

> ### P12 K1 source names
>
> Generate runs over relative and absolute arguments, `-f`, `-I` and includes found next to the including file, macro expansions, `` `line `` directives and symbolic links. Run them from the root, from a subdirectory and from a directory outside the sources, with no root, the sources' root, an ancestor and an unrelated directory. Check every row kind against the table, and that no name is absolute or has a `.` or `..` component. Check that the digest and all other bytes are those of a run without the option, from source and saved SIR, on every tier. Check merges of equal tables, different tables and a file without a table, in both orders, and input errors of the option. Include mutants that write the design's name unchanged, shift the table by one, put names in the digest, or keep a table that differs.

### 承認されたときの文書の更新

- P10 計画の「Rules for these outputs」と P12 計画の「Rules that hold for P12」：コマンドラインで与えたパスは `args` に写し、ソースの名前はカバレッジの根からの相対で書く。
- P12 計画で、M4 の横に K1 を挙げる。
- CHANGELOG の行は実装と一緒に加える。

## 8. 試験

`tests/cli/` に、上の TEST_SUITE の文の軸を持つ生成した行列を加えます。期待する名前は生成器から来ます。生成器は自分でディレクトリを配置し、根からの各ファイルのパスを知っているので、slang からは取りません。確かめること：

- **表と行。** `len(sources)` が `--dump-sir` の設計の表の長さに等しいこと。各行の `sources[source[0]]` が、その行を書いたファイルを指すこと。line、branch、toggle、coverpoint、cross、`cover property`、`cover sequence`、後には `expression` について。
- **パス。** 同じディレクトリから、相対と絶対の引数で同じ表になること。下のディレクトリからの実行は、既定の根では `../` のファイルが空の名前になり、`--coverage-root=..` では根からの実行と同じ表になること。ソースの外のディレクトリからの実行で、`..` を持つ名前がないこと。根へのシンボリックリンクと根そのもので同じ表になること。
- **漏れないこと。** 絶対パスや、`.` か `..` の要素を持つ項目がないこと。試験のホームに見立てたディレクトリの名前がファイルに現れないこと。
- **ほかは変わらないこと。** `--coverage-root` の有無で、ダイジェスト、行、結果ファイルが同じであること。ソースからと保存した SIR から、VM、native、`--tier-check` で。カバレッジファイルを書かない実行は、どこにもフィールドを加えないこと。
- **併合。** 等しい表は残ること。異なる表と、表のないファイルを含む場合は、どちらの順でも知らせたうえで省くこと。回数は変わらないこと。
- **入力エラー。** 存在しないディレクトリ、ファイル、空の値、繰り返したオプションが、シミュレーションの前に終了コード 2 になること。
- **変異。** TEST_SUITE の文のとおり。

kirimasim-unr は、その読み手と一緒に自分の試験を加えます（段 3）。

## 9. 保守者への問い

**2026-12-14 の回答：** 5 つとも (a)。1 は最上位の表 `sources`（番号は変えない）、2 は名前をカバレッジの根（`--coverage-root=<dir>`、既定は作業ディレクトリ）からの相対で書き、根の外は空、3 は表の異なるファイルの併合では表を省いて標準エラー出力で知らせる、4 はマクロの中の位置を、マトリクス付きの別の修正にする（マクロで宣言した covergroup が内部エラーになったため、同じ日に始めた）、5 は別のディレクトリから読む保存 SIR の限界を仕様に書く。

1. **K1 にどう答えるか。**
   - (a) すべてのカバレッジファイルに最上位の表 `sources` を置き、番号は変えない。**推奨。**
   - (b) 番号の決め方を定める（コマンドラインの順、続いてインクルード）。
   - (c) 両方。

   根拠：3 節の項目 1。(b) は複数ファイルの設計の SIR とダイジェストを変え、それでも読み手には名前がありません。
2. **ホストのパスをどう書くか。**
   - (a) H3：根からの相対。根は既定で作業ディレクトリ、`--coverage-root=<dir>` で別に選べる。根の外は空。**推奨。**
   - (b) H1：設計の名前そのまま。利用者名を含みうる。
   - (c) H2：作業ディレクトリだけ。オプションなし。
   - (d) H4：オプションを与えたときだけ表を書く。

   根拠：4 節。
3. **表の異なるファイルの併合。**
   - (a) 表を省き、標準エラー出力で知らせる。**推奨。**
   - (b) 併合を拒む。
   - (c) 最初の入力の表を使う。

   根拠：3 節の項目 5。
4. **機能カバレッジとディレクティブの行の、マクロの中の位置。**
   - (a) K1 の後の別の修正にする。M1 の位置の規則（呼び出し位置、インクルードしたファイル）をすべての種類の行に当て、専用の行列を付ける。**推奨。**
   - (b) K1 に含める。
   - (c) そのままにする。

   根拠：5 節。動かす行の識別が変わるので、名前を加えるだけの変更に乗せるべきではありません。
5. **別のディレクトリから読み込む保存した SIR。**
   - (a) 仕様に限界を書く。**推奨。**
   - (b) 保存した実行のディレクトリを SIR に記録する。形式の変更で、保存した設計にホストのパスが入ります。

## 途中で見つけたもの（K1 の外）

基準で測ったもので、ここでは直していません。それぞれに issue か修正が要ります。

- **マクロで宣言した covergroup が内部エラーになります。** マクロの展開の中で `covergroup ... endgroup` を宣言するモジュールは、終了コード 3 と「SIR verifier: ... invalid coverage item location or threshold」で終わります。カバレッジのオプションがなくても同じです。同じ covergroup を展開せずに書くと動きます。この文面の issue は GitHub に見つかりませんでした。
- **`tools/merge_coverage.py` はトグルのファイルを拒みます。** 受け付けるのは `code-1` と種類 `line`、`branch` だけです。`--code-coverage=toggle` のファイル二つの併合は "incompatible code coverage definitions" で失敗します。ASSERTION_COVERAGE_SPEC の「Toggle points (P12 M3)」は、それにも併合の規則を保つとしています。
- **マクロの中の `cover property`** は、マクロのバッファの番号と列 0 を持ちます（5 節、問い 4）。
- **`` `line `` 指令**のもとでは、行は指令の行番号を持ちますが、名前はそのバッファの最初の名前です（2 節の項目 6）。`` `line `` のもとでカバレッジの行がどの名前とどの行を持つべきかは、定められていません。
- ある例で、`cover property` のモジュール項目が、試行が 4 回あるのに回数 0 の `line` の行を持っていました。調べていません。

## 今は提案しないもの

- ファイルごとの内容のハッシュや大きさ。入力の同一性は P10 M3（設計の指紋）が扱います。
- 結果ファイルの `first_error.file` への根の適用。同じ名前の付け方をしています（2 節の項目 2）。
- 表の番号の付け直し（案 B）や、ファイルごとに一項目にすること。
- ダイジェストに名前を入れること。

## 未確認

- Ibex と CVA6 の項目数と、それによるバイト数。
- macOS 以外の系と、別のドライブのパス（4 節）。
- kirimasim-unr、`tools/merge_coverage.py`、kirimasim-regress 以外の読み手。
- kirimasim-tests リポジトリの期待する出力が、カバレッジファイル全体を固定しているか。このリポジトリでは、カバレッジファイルを保存している試験はありません。試験は二つの実行のファイルを比べるか、フィールドを読みます。
- `cover property` のモジュール項目が回数 0 の `line` の行を持っていた理由（上記）。
