# P2の提案：SIR v1――tier 2へ渡せる形の確定

[English](sir-v1-proposal.md)。**2026-11-22 に P2 完了。** P1 完了時の `241e6aaf` を基準に SIR 形式 1 と C ABI 0.5 を確定しました。[終了時の検証結果](p2-runtime-review.ja.md)に試験結果、配置、操作ごとの判断をまとめています。

以下の 2026-10-24 の提案と日付付きの追記は当時の検討記録です。実装された契約は [SIR_SPEC](../spec/SIR_SPEC.ja.md) と [RUNTIME_ABI](../spec/RUNTIME_ABI.ja.md) に記載しています。

**棚卸しの追記（2026-10-25）：**下の表は2026-10-24の時点の記録として保ちます。
承認済みの[配列メソッドの実装](runtime-array-methods.ja.md)で、`ContainerSwapValues` /
`container.swap.values`と`Heap::swapValues`を追加しました（SIR_SPEC 5.8、RUNTIME_ABI 6）。
この追記時点のenumは127項目でした。124項目の記録の後に`container.swap.values`・`activation.enter`・
`activation.leave`を追加しました。P2のschema・ABIを凍結する前に、Op/API全件の棚卸しを更新します。
formatVersionは0、C ABIは0.3のままで、この追記でv1の詳細案を承認した扱いにはしません。

承認済みの[遅延sideの実装](delayed-gate-state-execution.ja.md)では、`drive.delay`に任意の
型付きside組、C++の`Scheduler::driveDelayed`にコピーするside更新を追加しました。
凍結前に被演算子とAPIの署名も棚卸しし直します。opcodeや外部C ABIの項目は増やしません。

**一覧の再生成（2026-11-15）：** 付録Aはv1の基準`241e6aaf`の170命令名を覆います。
元の124件の説明は時点を明示して保ち、追加46件は実装済みの検査関数を要約します。
生成器は英日の名前・順序・掲載範囲を検査し、説明の意味は検査しません。付録Bは
元の時点の記録を保ちます。形式・ABI・CIの方針は変更しません。

## 承認された方針（2026-10-24）

推奨時に説明した留保を含め、次の方針が承認されました。

1. P1を優先しながらP2を並行準備し、SIR v1の凍結はP1の完了を判定したコミットで行います（2026-11-07に修正、下記）。
   旧仕様のP1中の最終文法確定をP2へ移し、他のP1範囲・合格条件はP1に保ちます。
   P2のgateが揃うまでformatVersionは0です。
2. dump表・定数identity・宣言した個数を保存する完全な正規record形式v1を使います。
   移行中は既存v0診断出力を保ちます。正確な文法・schema・公開CLI名は後続レビューです。
3. 共通schemaからOp enum・名前・基本検証metadata・仕様表を生成し、CIで照合します。
   複雑な型規則は名前付きvalidatorにします。棚卸しで見つかった意味の不足は別に解決します。
4. 16byte cell・8byte整列を保守的な評価基準にし、測定してから配置を凍結します。
   参照tokenの表現はP1のactivation・寿命規則が固まってから決めます。
5. C境界は待ち・process管理・container・fileなどの型付きサービス単位で整理します。
   付録Bの182個のA行（P3までにレビュー済みのサービスで満たす操作）は対応漏れを調べる候補であり、182公開関数や名前・prototypeの
   一括承認ではありません。tier 1のC++直接呼び出しを保ち、P2の間はABI 0.xとし、
   ABI 1.0はP3で宣言します（2026-11-07に修正、下記）。
6. 解析別表の形式と失効規則をP2で決め、欠落・古い結果はunknownとします。
   アルゴリズムの選定と実装はP3です。

承認された準備順は、**Op schemaと照合 → v1パーサと往復検査 → 意味の共有とサービスAPI設計
→ frame・ABIの凍結**です。6節の詳細は後続レビューで決めます。この記録は文書の更新であり、
P2の開始・完了、本書の全詳細、承認待ちのP1意味修正案を承認した扱いにはしません。

**文書同期（2026-10-24）：** 承認済みの方針とP1後のP2での確定期限を、
SIR_SPEC 1・9・11、RUNTIME_ABI 4.2・8、P1_SCOPE、README、ARCHITECTURE、P1_SUPPORTへ
反映しました。6節の文法・サービスAPI・ref配置の詳細はレビュー待ちです。
2節の棚卸しは元の時点の記録を保ち、そこに挙げた旧P1文法期限は今回修正済みです。

**P2レビュー後の修正（2026-11-07に承認）：** bf081ac5に対するレビューにより、方針を次のとおり修正します。
下の本文と食い違うところは、こちらに従います。

- **凍結の基準（方針1・D7・M5）：** SIR v1は、P1の完了を判定したコミット（P1_SCOPEの閉じた一覧による）で凍結し、v1の基準として記録します。その後にP1が足すOp・型・フィールドは、D1の版の規則に従って後の版に入れます。P2の他のgateが揃った時点でP1の完了がまだなら、保守者がそれより前のP1のコミットを基準に指定できます。**P1の完了は2026-11-15に`241e6aaf`で判定したので、`241e6aaf`がv1の基準です。**
- **ABI 1.0（方針5・D4・M3）：** ABI 0.xはP2の間続け、ABI 1.0はP3で、第2層がkernelの関数表だけで小さなmodelを動かせた後に宣言します。M3の境界fixtureは0.xで行います。
- **slotの記憶域（D3・M3）：** M3は、生成コードが直接読むslotの記憶域（RUNTIME_ABI 4.2）も定めます。領域ごとに1つの語の配列、要素あたりの語数は4値で2×ceil(幅/64)（64ビットごとにa語とb語を交互）、2値でceil(幅/64)、それ以外は1語、それにContextが渡す先頭ポインタとoffset表の形です。強度を持つネットの記憶域を生成コードが直接読むかは、M3で決めます（未確認）。
- **frame（D3）：** frameの変数をslotと同じ要素あたりの語数の規則で持つ案を、16byte cellと並ぶ候補にします。凍結するのは割り付けの規則ではなく、配置の記述子（変数ごとのoffset・サイズ・整列・符号化の種類）です。決める前に、両案をPERFORMANCEの基準で測ります。
- **種類ごとのrecord（D1）：** operandとtypeEntryは、種類ごとにフィールドを固定したrecordにします。種類に関係のないフィールドは書けません。名前は機械可読なschemaに従います。
- **1つの関門（M1・M2）：** 検証済みのDesignを表す型を作り、frontとparse1だけがそれを作れ、VMと後の層はそれだけを受け取ります。VMの重複した検証は、その型ができた後に除きます。型規則をschemaへ移すとき、chandleの大小比較（6.14）とrealのケース等価（表11-1）をverifierが受け付けないようにし、2-aの緩い点と合わせて陰性テストを足します。型の短い設計を、コードの前にレビューします。
- **schema（方針3・H1b）：** schemaは、src/sir/include/kirimasim/sir/に置く2つのX-macroの定義ファイルにします。Op 1個を1行に書くops.defからOpのenumとopNameを作り、recordのフィールド1個を1行に書くrecords.defは、コンパイル時にstructと照合します。Pythonの道具が両方を読んで本書とSIR_SPEC 9の表を書き、ビルド時の生成はしないので、ビルドにPythonは要りません。両方が今のstructとOpを覆ったら、tools/sir_schema_drift.pyを--strictで動かします。往復の検査は、最初のprint1とparse1（M2）から始めます。

## 1. 目的と範囲

**フェーズP3で作るtier 2（C++へのAOT生成）**と、P3後に採否を判断する将来の
tier 3（JIT）を、tier 1と同じSIRとカーネルから作れる状態にします。新しいIRは
作りません。P2は、完全な読み渡し・検証・実行境界の契約を確定する段階です。

テキスト文法とパーサ、全Opの定義、frame・値・参照の配置、C関数表、意味を共有する
ヘルパー、解析結果の別表の形式を対象にします。C++生成・JIT・X解析・static islandの
発見アルゴリズムは作りません。契約を完成させる名目で新しい言語機能をP2へ移しません。
Icarus対応に必要なクラス・動的データ・program・VPIなどは、引き続きP1の仕事です。
境界は**完了時のP1全体**を対象にし、付録Aの記録時点の124命令だけで凍結しません。
既存のP1条件と期待値は緩めません。tier 1はカーネルのC++ APIを直接呼び続けます。公開ヘッダと
生成コードのC++20、生成コードの例外・RTTI不使用も保ちます。

根拠：[SIR_SPEC 1・5.1・7.2・7.4・9〜11](../spec/SIR_SPEC.ja.md)、
[RUNTIME_ABI 2〜4・6・8](../spec/RUNTIME_ABI.ja.md)、
[CLAUDEの「意味を1か所で決める」](../../CLAUDE.ja.md)、[P1_SCOPE](../spec/P1_SCOPE.ja.md)。
提案の考え方はこれらの既存契約と以下のリポジトリ調査に基づきます。
外部シミュレータや外部プロジェクトの実装コードは参照していません。

## 2. 棚卸し：事実・不足・確認方法

基準はフェーズ番号変更後の`d915150`で、実行コードは`c0388da`と同じです。
行番号はこの時点のものです。P1の変更後、凍結前には必ず棚卸しを更新します。
未確認事項には **not confirmed（未確認）** と、確認する方法を添えます。

### 2-a. Opの全件

付録Aは、v1の基準`241e6aaf`の**enum全170件**の一覧に更新します。
`tools/sir_op_inventory.py`は`ops.def`から命令名・テキスト名・行の順序を生成し、
英日それぞれの表にある説明を保ちます。説明の欠落・重複・廃止済み命令はエラーです。
`--check`で英日を検査し、オプションなしでは差分を表示、`--write`で両方を再生成します。
これは一覧の生成であり、実行可能な型規則metadataやM1の完了条件ではありません。

元の124件のオペランド・型・副作用の説明は`d915150`の履歴として保ち、今回は意味を
再監査していません。追加46件は`241e6aaf`のverifierを要約し、変動する行番号に代えて
`Verifier::checkInstr`または`verifyObjectInstruction`を記載します。
SIRに命令があることだけではソース言語の実行対応を意味しません。当初の根拠は
[design.h](../../src/sir/include/kirimasim/sir/design.h)、
[types.cpp](../../src/sir/types.cpp)のopName・isTerminator・isWait、
[verify.cpp](../../src/sir/verify.cpp)のcheckInstr（973〜2020行）です。
型欄は実装済みの検査の要約で、規格全体の正しさの証明ではありません。
共通条件はTemp/Constの値、範囲内のID・選択、明示的なドメイン変換、整数幅が正、
命令のソース位置です。配列・ref・出力の実引数にはslot/frameも使います。
「may」は停止の可能性で、必ず待つとは限りません。空のjoinや真のwait条件は
直ちに進めますが、isWaitはwait.cond・call.task・join_none以外のforkを待ち境界に
数えます。この境界をSSA一時値がまたぐことはできません。

当初の時点で記録した仕様とコードの違いです。SIR v1の前に見直します
（`CondX`は現在存在します。他の指摘は今回再監査していません）。

- 5.2の命令表は「例」で、全件を定義する表ではありません。`inside`と`cond.x`が
  載っていますが、enum・opName・verifierにはありません。insideは
  front/lower_expr.cpp:2302〜2335で比較・論理演算・分岐へ展開します。
  cond.xにはこの時点で対応するOpがありません。承認済みの診断契約を黙って消さず、
  実装するか、代わりの表現を仕様修正として決める必要があります。
- `rnand`・`rnor`・`rxnor`は実在しますが、5.2は「否定も」とだけ書きます。
  分岐とreturnは5.1・7.2・9、コンテナとpattern.formatは5.8・5.9に分散しています。
  現状の5.2だけとenumの名前を照合しても一致しません。
- 5.2にはXを作りうる命令のフラグと、値とは別の比較マスクの説明がありますが、
  InstrにX生成フラグはなく、Operandにもマスク種別はありません。定数はa/bワード、
  match.maskは値とモードを使います。X生成可能性がOp固有か条件付きかを定義します。
  解析で証明した事実をSIRへ混ぜることはしません。
- 4.1・4.3のクラス・連想配列・unpacked unionの構想には、まだTypeKindや
  TypeEntryKindに実装のないものがあります。11ではstreaming・代入パターン・
  動的データ命令が将来の項目ですが、一部は既存のlowering・5.8・5.9にあります。
  表示用pattern.formatだけでソース`%p`や全代入パターンを実装したことにはなりません。
- verifierの検査範囲は均一ではありません。Syscall/Builtinは主に名前を検査し、
  完全なシグネチャ表はありません（1877〜1909）。Loadはオペランド0がSlotのときに
  型を比べるだけの分岐です（1280〜1283）。非修飾refや添字付きrefの書き込みは
  通常のstoreと同じ対象型検査を持ちません（1400〜1448）。これはコード調査による
  指摘です。不正なDesignを実際に受理してどう動くかは **not confirmed** であり、
  独自のverifier陰性テストで確認します。既存の期待値は緩めません。
- SIR_SPEC 11とtext.hの文法確定・読み戻しの期限はP1です。本案のP2確定へ変更する
  ことには人の承認が必要です。これを理由にP1の他の義務が終わったとはしません。

### 2-b. 現在のテキスト形式（format 0）

[text.cpp](../../src/sir/text.cpp):26〜403と[text.h](../../src/sir/include/kirimasim/sir/text.h)は
出力だけを実装します。追跡対象のsrc/sirとdriverにはSIRの読み戻しパーサや入口が
見つかりませんでした。[version.cpp](../../src/sir/version.cpp)は0を返し、toTextは別に
`; sir format 0`を固定文字列で出します。「読み戻せる」は目的で、往復の実装は未完成です。

以下はwriterから抽出した現行文法の骨格で、承認済みの完全な文法ではありません。
NLは宣言・命令の区切り、IDは10進数、Qは引用符で囲むbyte列です。
エスケープは`\"`・`\\`・`\n`・`\t`、制御byteは`\xHH`、他はそのまま出ます。

```ebnf
text0       = "; sir format 0", NL, "precision", time, NL,
              { source }, { instance }, { type-row }, { pattern-row },
              { slot-row }, { alias }, { subroutine }, { process } ;
source      = "source", uint, Q, NL ;
instance    = "instance", uint, Q, "def=", Q, "parent=", (uint | "-"),
              [ "package" | "unit" | "program" ], NL ;
slot-row    = "slot", slotref, Q, ":", value-type, { dimension }, slot-kind,
              "inst=", uint, [ "sub=", subref ], [ "type=", typeref ],
              [ "driver-of=", slotref, "strength=(", uint, ",", uint, ")" ],
              [ "flags(", flag, { ",", flag }, ")" ], NL ;
alias       = "alias", Q, "->", slotref, NL ;
body        = "{", [ location ], NL, { frame-row }, block, { block }, "}", NL ;
frame-row   = "frame", frameref, Q, ":", value-type,
              [ "<", value-type, ">" ], { dimension }, [ "type=", typeref ], NL ;
block       = blockref, [ "(", tempref, ":", value-type,
              { ",", tempref, ":", value-type }, ")" ], ":", NL, instruction,
              { instruction } ;
instruction = [ tempref, "=" ], opname, [ value-type ],
              [ operand, { ",", operand } ], [ location ], NL ;
operand     = tempref | "const", value-type, literal | [ edge ], slotrange
            | frameref, [ bitrange ] | [ edge ], subref | processref
            | typeref | patternref | scoperef | Q
            | blockref, [ "(", operand, { ",", operand }, ")" ] ;
location    = ";", uint, ":", uint, ":", uint ;
```

省略した現行生成規則も有限のwriter分岐です。type行はenum値、packed/unpackedの
メンバー、配列の要素・次元、UDP行、dynarrayとqueueの容量を出します。
pattern行は種類・値・要素・個数・タグ、enum名とmember名のescape・bit位置を出します。
subroutineは名前・種類・automatic/static・may-wait・instance・戻り型・frame-of・param、
processは名前・種類・instance・parent・trigger/iff・writes/drivesを持ちます。
wait.eventのguardは**カンマなしの`iff @N`**、ブロック引数はcount分の後続operandです。
@Nは役割によってprocessかsubroutineかが決まります。カンマだけで分割しては
復元できません。text.cpp:103〜125・202〜239・287〜319・357〜400が根拠です。

現在の省略・情報損失は次のとおりです。SIR_SPEC 2・9とDesignを照合しました。

| 項目 | 現在の出力 | 読み戻しへの影響 |
| --- | --- | --- |
| dumpScopes・dumpVars | ない。2節が省略を明記 | $dumpvarsの行番号や波形選択を復元できず、verifierのdump表検査にも必要 |
| numScopes | ない | 使用済みIDから最小個数は分かるが、未使用の末尾を復元できない |
| process/subroutineのnumTemps | ない | 最大TempId+1は推定できるが、未使用分は失われる |
| slotのoffset/domain | offsetは省略、domainは型から決まる | 承認した対象layoutから再計算し、nativeアドレスは保存しない |
| 主たる名前 | slot名と同じaliasは省略 | 再構築が必要。元の名前表の順序・重複は表現されない |
| 定数表のID・未使用定数 | 使用箇所・enum・patternで値を直接表示 | 再internでIDや順序が変わり、未使用定数が消える |
| real/shortrealのbit | to_charsによる10進表示 | 全NaN payload/signを保持する保証がない。具体的な失敗入力は **not confirmed**。IEEEの分類とpayloadで検査する |
| operandのcount・edge・role | 括弧と文脈に展開。@Nは多義 | Opと表の種類に基づく解析が必要 |
| sources・instance種別・frame/target・pattern | 種類に応じて出力 | IDとbyte列を保つ。ソースパス正規化は別に決める |
| 非適用field・未知flag bit・位置の欠落 | writerは適用fieldと既知flagのみを出し、line=0の位置を省略 | 未検証structの全bitを保存するdumpではない。v1では非正規fieldを拒否するか明示保存する |
| contのdrives | writesと同じなら省略 | contのときだけdrives=writes、他は空と復元する |

現行dumpテストは**29設計**、固定P1母集団は**1,466項目**です。どちらも現状では
読み戻しのテストではありません。母集団の全設計がこの時点でloweringできるかは
本調査では **not confirmed** です。現時点の未対応を記録し、P1後のP2完了時には
全設計で往復できることを要求します。成功した部分だけを母集団と呼び直しません。

### 2-c. VMのカーネルC++ APIとC関数表

付録Bはvm.cppから参照するカーネル関数・メンバーの全件です。同じ関数の複数の呼び出しは
行番号を併記します。wide算術へ渡す関数ポインタ、kw別名、Rng別名、safe-point hookの
scheduler別名も含みます。データ型、enum値、集約初期化、暗黙の自明なコピー、std・SIR・
VMの関数は対象外です。HeapRoot生成とID/statusの小さなアクセサも明記します。
カーネル内部の推移的な全呼び出しグラフを主張する一覧ではありません。
既存コンパイラのASTでも呼び出しを照合しました。P1で別名が増えたら更新が必要です。

[abi.h](../../src/kernel/include/kirimasim/kernel/abi.h)は**ABI 0.3、呼べるfieldが18個**です。
add_process・start・wait_delay・wait_event・wait_monitor・wait_named・write・schedule_nba・
trigger・trigger_nb・triggered・time・request_end・ending・fail・slot_words・wait_any・wait_mixedです。
[abi.cpp](../../src/kernel/abi.cpp)がC++の同じ処理へ適合します。
ただしwaitNamedのflushPoint=false（join用、1383行）はCのwait_namedにはありません。
heapを含むmonitorの情報も現在のC構造体にはありません。名前付きの混合waitAnyには
wait_anyだけでなく**wait_mixed**が対応します。

不足の群はRUNTIME_ABI 4.2の「待ち・スケジューリング」「値の書き込み」「時刻・終了」
「システムタスク」「オブジェクト」「報告」で分類します。Context・counter・stack・
host初期化は4.2にはない基盤なので、3・5・9節に基づく例外として区別します。
純粋な公開inline値演算は3節の経路で、C関数表にあるとは書きません。

### 2-d. vm.cpp内にある意味の判断

命令と型の選択を超える条件を、行番号・重複の理由・移動先で整理します。
すべてを不具合と断定する一覧ではありません。機械的なdispatch、frame再利用、
ブロック引数の同時コピーで使う小bufferの選択はVMに残せます。

| dfd5f7c2のvm.cppの関数・仕組み | 命令と型以外の条件／重複する判断 | 移す先／影響する仕様 |
| --- | --- | --- |
| `parseDigits`, `toReal`, (関数の外), `fromReal`, `integerToReal`, `truthOf`, `messageTime`, `isTrue` | 数字文字列の受理、符号付き整数/実数変換、実数truth、X/Z分岐、時刻の綴りが値に依存する | 純粋値はvalsem、診断・時刻表示はkernel。VALUE_SEMANTICS 3/7、SYSTEM_TASKS 10 |
| `Interpreter::Interpreter`, `Interpreter::run` | frame ref/配列、既定slot bit、driverの初期X、要素別event、force復元が記憶域と由来で変わる | front/SIRの共通layout descriptor、kernelの初期化/hold。SIR 3/7.4、ABI 4.3 |
| `Interpreter::run`, `Interpreter::sensitiveWhileRunning`, (関数の外), `Interpreter::waitTriggers`, `Interpreter::withIff`, `Interpreter::processGroup`, `Interpreter::runProcess` | RNGの生成順、program origin、static-init順、時刻0起動、感度の登録時点がprocess種別/状態で変わる | frontが明示descriptor、kernelが起動・感度・program方針。SIR 7.1/7.6、SCHEDULER 6/12 |
| `Interpreter::ended`, (関数の外), `Interpreter::tryRelease`, `Interpreter::sweep`, `Interpreter::childrenFrom`, `Interpreter::joined`, `Interpreter::waitJoin`, `Interpreter::fork`, `Interpreter::disableFork` | 子のbirth/group、空join、終了後の子孫保持、報告をflushしないjoin待ち | kernelのprocess/activationサービス。SCHEDULER 10、ABI 4.2/4.3/6 |
| `Interpreter::changesState`, (関数の外), `Interpreter::typeOf`, `Interpreter::runBody` | Postponedの書き込み禁止がlocal/static subroutine記憶域と外部/heap refを区別 | kernelのeffect検査、frontの対象scope/provenance。SCHEDULER 2.2、SIR 5/10 |
| `Interpreter::ticksOf`, (関数の外), `Interpreter::runBody`, `Interpreter::execute` | 未知delayは0、上位ワードや時刻overflowは実行エラーになる | valsemのdelay変換、kernelの時刻上限。SIR 1/7.2、SCHEDULER 8 |
| `Interpreter::elementOf`, (関数の外), `Interpreter::storeBits`, `Interpreter::indexOf`, `Interpreter::checkBounds` | 宣言方向、未知/範囲外添字、切り詰め、位置別警告回数 | frontが次元/windowを保持、valsemが添字/clip、kernelが診断。VALUE_SEMANTICS 3.11、CLI 2.2 |
| `Interpreter::newVars`, (関数の外), `Interpreter::enroll`, `Interpreter::retire`, `Interpreter::frameElem`, `Interpreter::frameVar`, `Interpreter::isArrayParam`, `Interpreter::isRefParam`, `Interpreter::readArray`, `Interpreter::readArgs`, `Interpreter::bindArgs`, `Interpreter::readOuts`, `Interpreter::writeOuts`, `Interpreter::fillDefault`, `Interpreter::call`, `Interpreter::callWith` | 初期化、全引数の捕捉、ref束縛、static/automatic copy-out、disable時の出力抑止 | frontの明示call binding、kernelのactivation/ref寿命と共通copy。SIR 7.4/8、ABI 4.3 |
| `Interpreter::frameRef`, (関数の外), `Interpreter::refStep`, `Interpreter::slotRef`, `Interpreter::isHeapRef`, `Interpreter::isFrameRef`, `Interpreter::refWord`, `Interpreter::refSlot`, `Interpreter::refElem`, `Interpreter::rootContainer`, `Interpreter::rootActivation`, `Interpreter::rootReference`, `Interpreter::rootPendingValue`, `Interpreter::collectionLimit`, `Interpreter::collectSafePoint`, `Interpreter::collectRoots`, `Interpreter::refLayout`, `Interpreter::localRef`, `Interpreter::typedRef`, `Interpreter::receiverType`, `Interpreter::valueHeapType`, `Interpreter::readReceiver`, `Interpreter::storeReceiver` | slot/frame/heap tag、古いidentity、call/report/NBAのroot、入れ子receiver | kernelの不透明ref/root visitor、frontのdescriptor。SIR 5.8/8、ABI 6 |
| `Interpreter::heapStatus`, (関数の外), `Interpreter::prepareHeap`, `Interpreter::executeContainer`, `Interpreter::executeHeapRef` | heap statusの言語診断化、確保、通知、実receiverによるqueue操作 | kernelのcontainer facadeと共通診断、valsemのcell規則。SIR 4.2.1/5.8、ABI 6 |
| `Interpreter::runBody` | step上限、分岐checkpoint、callback後cancel、時刻overflowとend note | kernelのcheckpoint/status/error。SCHEDULER 16、ABI 4.4 |
| `Interpreter::runBody`, `Interpreter::guard`, (関数の外), `Interpreter::runWaiter`, `Interpreter::isWriteTarget`, `Interpreter::collectReads`, `Interpreter::depsOf`, `Interpreter::freshVars`, `Interpreter::keepHeapRead`, `Interpreter::dropHeapWaits`, `Interpreter::reportHeapMonitorLimit`, `Interpreter::readsOf`, `Interpreter::waitCond` | watch/guard/named event、null、read依存の発見、呼出先local除外、heap依存 | front/SIRで意味上のread/effect、kernelでref束縛と待ち管理。SIR 7.2/8、SCHEDULER 9.5 |
| `Interpreter::runBody`, `Interpreter::holdLevel`, (関数の外), `Interpreter::partOf`, `Interpreter::overrideStart`, `Interpreter::dropIdle` | descriptorとhold状態に基づくfile/global monitor、保持bitの復元 | kernelのmonitor/override。SIR 5.6/7.1、SYSTEM_TASKS 4/6.2 |
| `Interpreter::unwindsHere`, (関数の外), `Interpreter::goOn`, `Interpreter::leaveScope`, `Interpreter::killChildren`, `Interpreter::disable` | scope/task disableがcall深さとbirthでactivation/子孫をunwindしcopy-outを抑える | kernelのactivation/unwind、frontのscope ID/exit。SCHEDULER 10.4/10.7 |
| `Interpreter::defaultValue`, (関数の外), `Interpreter::fillDefault`, `Interpreter::resolve` | 無効状態の既定値、driver maskと幅に基づくstrength解決 | valsemの参照意味、kernel高速版。SIR 3.5、VALUE_SEMANTICS 5 |
| `Interpreter::executeWide`, (関数の外), `Interpreter::wideHandles` | wideのunknown/select/reduction/power/shift/論理含意にローカルな値判断がある | valsemとkernelの幅汎用helper、VMは型/幅dispatchだけ。VALUE_SEMANTICS 3/7 |
| `Interpreter::execute` | 文字列繰り返し警告、未知条件の合流、文字列添字、shortreal丸め、実数truth | valsemの規則、kernel文字列/実数演算と診断状態。VALUE_SEMANTICS 3.9/7.3–7.6 |
| `Interpreter::execute` | refの種類と無効要素、NBA捕捉、遅延assertionの引数、null event | kernelのref/NBA/report、frontの明示capture。SIR 5.3/5.7/8 |
| `Interpreter::scanFormat`, (関数の外), `Interpreter::scanTarget`, `Interpreter::scanPlan`, `Interpreter::scanWidths`, `Interpreter::scanned`, `Interpreter::scannedWord`, `Interpreter::memoryFile` | 未知scan形式、readmem方向/既定範囲、scan書戻し、部分fread、memory出力の直接stdio | kernel scan/memory-file facade、valsem変換。SYSTEM_TASKS 6/7 |
| `Interpreter::builtin`, (関数の外) | null triggered、文字列method境界、case folding、数字規則、substring範囲 | valsemの参照意味とkernel string-method facade。VALUE_SEMANTICS 7.6、SYSTEM_TASKS |
| `Interpreter::executePattern`, (関数の外), `Interpreter::realOf`, `Interpreter::formatValue`, `Interpreter::formattedResult`, `Interpreter::formatOperands` | patternの走査/union view、実行時container長、format引数消費 | frontが表示layout、kernelが捕捉/走査/表示。SIR 5.9、SYSTEM_TASKS 3.9/3.13 |
| `Interpreter::warnOnce`, (関数の外), `Interpreter::isProcedure`, `Interpreter::rngOf`, `Interpreter::urandom` | 警告の重複抑止、procedure/initializer RNGの選択、seed再設定 | kernel診断/RNG Contextサービス。SYSTEM_TASKS 12/13、UNSPECIFIED K1–K3 |
| `Interpreter::stacktrace`, (関数の外), `Interpreter::dumpSetup`, `Interpreter::dumpWarning`, `Interpreter::fileTargets`, `Interpreter::syscall` | stack診断scope、dump種別、descriptor検査、timeformat、fatal/exit、分布乱数、plusargs、syscall変換 | frontがtask/method IDとmetadata、kernelがtask facade、valsemが変換。SYSTEM_TASKS、WAVEFORM、ABI 4.2/4.4 |

実行時の状態を調べる処理をfrontへ移しません。スケジューラの判断はvalsemへ置きません。
両tierは同じkernelの操作へ入り、高速な値演算をvalsemと突き合わせます。
型・幅による実装の選択は機械的なtierの処理です。参照・root・cancelは承認済みの
動的コンテナ契約を守って共有します。

### 2-e. 未確定事項をいつ決めるか

SIR_SPEC 11とRUNTIME_ABI 8の各箇条書きをすべて分類しました。
P4以降にできるのはP1で必要な範囲の外だけです。

| 出典・未確定事項 | P3（C++生成）前に必要 | P4以降でよい部分 |
| --- | --- | --- |
| SIR 11 streaming/代入パターン | P1完了時の全encodingを明記し、表示と構築を区別、P1の追加Opもschemaへ入れる | P1外の追加機構のみ |
| SIR 11 unpacked union | 完了P1が受けるなら配置を確定、他は明示拒否と範囲を記録 | 必要なP1外の広いunionのみ |
| SIR 11 frameサイズ/整列 | 共通descriptorとlayoutが必須 | 現存型は延期しない |
| SIR 11 class/dynamic/random/assertion/coverage命令 | 完了P1のclass/dynamic/VPIに必要な表現、古い一律後回し記述を解消 | P1外のconstraint/assertion/coverageはP4 |
| SIR 11 階層解決 | frontの規則とエラーを確定、実行時はIDのみ | P1外の追加解決機構 |
| SIR 11 テキスト文法 | P2文法/パーサ/往復。「P1末」の修正を明示承認 | SIR v1に必要な部分は延期しない |
| SIR 11 slang対応表 | P1受理構文からSIRへの全対応と明示拒否 | 後の言語追加 |
| ABI 8 関数表/C構造体 | P1の全実行効果とmodel loadに必須 | 本当に後の機能だけのentry |
| ABI 8 status/error ID | 意味・構造化エラー・ソース対応を確定 | 意味を変えない診断追加 |
| ABI 8 一時値/共有frame | SSAは待ちをまたがず、捕捉FrameVarとscratchを分離 | tier切替の実行採否はP3 |
| ABI 8 Windows | C幅・calling convention・loader所有を決め、Windows AOT有効化前にMSVC C++20 fixture | 完全なWindows AOT toolchain/性能検査はP3。load実行は検査まで **not confirmed** |
| ABI 8 class/mailbox/weak GC/fiber/DPI task | P1に必要なclass root/寿命・親frame保持、拡張可能なhook | P1外のweak/mailbox/fiber/DPI taskはP4 |
| ABI 8 子が使う親frame保持 | activation所有/layout/rootの口を今決める。capture案は2026-10-25に承認済みで、実装は未完了 | P1に必要なら延期しない |
| ABI 8 DPI exportのfinish/引数寿命 | 一般の終了/status/借用buffer寿命は今決める | DPI特有のexport/svLogicVecVal/open arrayは、P1に不要な部分はP4 |
| ABI 8 並列static island | 副作用要約と逐次参照意味を記録 | thread分割/並列実行はP5 |

## 3. 設計詳細（方針は承認済み、詳細の留保は上記参照）

### D1. テキスト文法・パーサ・版

**format 1は完全な正規record形式とする案を推奨**します。現行v0 dumpは移行中の
別の診断表示として残します。Designの意味に関わる全field、dump表、宣言した個数を
保存します。波形情報を捨てたり、IDを振り直したり、元ソースから別Designを再生成して
往復できたことにはしません。既存の道具で書く手製のbyte lexerとschema依存parserを使い、
パーサジェネレータの依存は足しません。公開前に既存verifierを通し、構文・検証エラーでは実行可能な
Designを返しません。確保前に個数・サイズ上限とoverflowを検査します。

外側・字句文法は次のEBNFです。合法なrecord・field・型・operandの役割は下表とD2で
決め、未知の属性を汎用的に受け入れません。WSはASCII空白・tab・CR・LFでtoken間に
許します。数や識別子の中には入れません。`//`コメントはLFまでで意味上の位置ではなく、
ソース位置は明示fieldです。designの後はEOFでなければなりません。
EBNFの引用terminal内のbackslashはC記法で、文字範囲はASCII順です。enum atomには
StaticInitなどschemaの名前を使い、旧表示のハイフン入り綴りを暗黙に受け入れません。

```ebnf
file       = "sir", "1", record, EOF ;
record     = ident, "{", { field }, "}" ;
field      = ident, "=", value, ";" ;
value      = sint | bytes | ident | list | record ;
list       = "[", [ value, { ",", value } ], "]" ;
sint       = [ "-" ], digit, { digit } ;
ident      = letter, { letter | digit | "_" | "." } ;
bytes      = '"', { printable | escape }, '"' ;
escape     = '\\', ( '"' | '\\' | "n" | "t" | "x", hex, hex ) ;
digit      = "0" | "1" | "2" | "3" | "4" | "5" | "6" | "7" | "8" | "9" ;
letter     = "A" … "Z" | "a" … "z" ;
hex        = digit | "a" … "f" | "A" … "F" ;
```

printableは0x20〜0x7eから引用符とbackslashを除いたbyteです。他は小文字のhex2桁による
`\xHH`とし、後続がhexでも必ず2桁だけ消費します。空文字・NULも表現します。
locale依存の数・指数表記・UTF-8検証は使いません。正規整数は0か先頭非0の数で、
plus・負の0は出しません。入力の余分な空白・コメントを受けても出力では正規化します。
boolはtrue/false、IDなしはnone、uintには負数や範囲外を認めません。wordはuint64全域です。
realは10進数ではなく**IEEEの生bit**をuintワードで保存します。ワードは下位から並べ、余剰bitは0です。

必須recordのfieldと出力順を以下で定義します。既定値・空listもすべて出します。
重複・未知のkeyは拒否し、vectorの位置がIDです。typeはkind,width,detail、locは
file,line,column、dimensionはleft,right、ownerはkind,id、rangeはslot,firstElem,
numElems,lsb,widthです。該当しないIDはnoneにします。

| record | field（順序も固定） |
| --- | --- |
| design | precision, sources, instances, types, patterns, slots, names, constants, subroutines, processes, numScopes, dumpScopes, dumpVars |
| instance | scopeName, definition, parent, kind |
| typeEntry | kind, name, value, items, fields, element, dims, inputs, sequential, rows, initial, maxElements |
| enumItem / field / udpRow | name,value / name,lsb,width,type / inputs,state,output |
| patternLayout | kind,value,enumerators,members,element,count,tag,tagEscaped |
| patternEnumerator / patternMember | name,value,escaped / name,layout,escaped,lsb |
| slot | name,type,kind,dims,flags,instance,subroutine,declType,driverOf,strength1,strength0 |
| nameEntry / constant | path,slot / type,aWords,bWords,bytes |
| subroutine | name,kind,automatic,mayWait,instance,params,returnType,frame,blocks,numTemps,frameOf,loc |
| param / frameVar | name,dir,type,slot,frameVar / name,type,declType,dims,target |
| process | name,kind,instance,triggers,writes,drives,frame,blocks,numTemps,parent,loc |
| trigger / block / blockParam | range,edge,guard / params,instrs / temp,type |
| instr | op,type,result,operands,loc |
| operand | kind,id,lsb,width,firstElem,numElems,count,edge,text |
| dumpScope / dumpVar | name,path,kind,parent / scope,name,range,type,width,slot |


各listの要素はschemaで固定します。sourcesはbyte列、wordはuint64、IDはuint32かnone、
enumは正規の名前です。先頭recordはdesign、入れ子のtagは表中のものとtype・loc・dimension・
owner・rangeに限ります。任意の拡張recordは実行しません。slot offsetは対象別の導出値で、
保存しません。未使用を含めIDはvector indexを保ち、operand kindも明記します。
drivesとdump情報は省略しません。凍結までに増えたP1 fieldもschemaへ加えます。
これは既存Designの交換表現で、別のIRや新しい命令集合ではありません。

保証は`print1(parse1(print1(D))) == print1(D)`のbyte単位の一致と、offset/cacheを除く
意味上のDesign一致です。parse直後にverifierが通り、実行とVCDの観測を保ちます。
非正規入力Tはprint1(parse1(T))で正規化し、次から固定点になります。一般のparse0は
約束しません。既存goldenはv0を保ち、移行するなら期待値だけの別の承認済み変更にします。
新しい往復jobは各設計をfrontでSIRにしてformat 1で往復し、既存.expectedを変更しません。
公開するv1 dump/loadのCLI名はCLI.mdの修正として承認が必要で、隠れた設定は作りません。

文法・schemaの承認、reader/writer、全件の往復、エラーとOp照合のgateが揃って初めて
`formatVersion()`を1にします。writer headerとloaderも同じ版の定義を使います。
1以降は解釈を変えうるOp・field・型・役割・意味の変更ごとに整数版を上げ、未知の版を
拒否します。正規byte列が変わる表示変更も版を上げます。enumの順序値をwire tagにせず、
必要な版移行は別の明示的な道具・決定にします。製品版・ABI major/minor・解析表schema版は別です。

**代案：** 現在の行単位文法を完全に拡張します。見た目の変化は減りますが、定数・dump・
個数の節とroleの区別が結局必要です。JSONと人向けdumpを分ける案もありますが、依存・
byte列・uint64の方針は別途承認が必要です。JSON/MLIR/FileCheckなどは導入しません。
**影響：** SIR 1・2・4・5・9・10・11、CLI 2、TEST_SUITEと期待値保護。

### D2. Opの定義を1か所に置く

sirに宣言的schemaを置き、名前・オペランド役割と個数・型関係のkey・結果・終端・
join種類を含む待ち・副作用・X生成可能性・仕様の節を記載する案を推奨します。
既存Pythonでenum・名前表・parserの構造検査・共通verifier・仕様の全命令表を生成します。
不規則な型規則は名前付きC++ validatorに残し、schemaがその関数名を列挙しCIが存在を検査します。
Syscall/Builtinにも意味のIDとシグネチャ表を置き、frontか共通load準備で名前を解決します。
tierごとに名前の意味を再解釈しません。

CIは一時ディレクトリで再生成し、保存済みの生成物との差とschema・enum・仕様表の
**集合の完全一致**を検査します。未知・欠落・重複・未処理・古い名前・型規則keyの不足は失敗です。
生成は意味の正しさの証明ではないため、行列・verifier陰性テスト・valsemとの比較も残します。
inside/cond.xは人が決めてから規範的な表にします。外部ジェネレータは要りません。

**代案：** 手書きswitchを保って抽出・照合します。初期実装は小さくなりますが、名前だけでは
役割・待ち・副作用が守れず、同じmetadataの検査が必要です。
**影響：** SIR 5・7・8・10、CLAUDEの意味を1か所で決める規則、TEST_SUITE。

### D3. 共通frameと参照の配置

SIRから一度計算する**対象別layout descriptor**を両tierで使う案を推奨します。
C++20のstatic_assertで生成側の配置も検査します。`sizeof(std::vector)`やnative classの
配置は境界に出しません。制御recordはkernel所有で不透明にし、payloadはoverflowを
検査するbyte offset・サイズ・整列・activation/root mapで記述します。

最初の保守的な案は、整数はceil(width/64)個（最低1個）、real・shortreal・string・event・
chandle・container tokenは1個のcellです。cellはuint64ワード2本の16byte、整列は8byteです。
型ごとの未使用bワード・上位bitは0とし、4値は既存a/b符号を保ちます。固定配列は宣言順で
右端次元が最も速く進みます。FrameVarId順にoffset=alignUp(previousEnd,8)、
全体size=alignUp(end,8)とします。unpacked集約のleafは確定したSIR descriptorに従います。

refはVMの現行bit tagを公開せずkernelの不透明tokenにします。未承認の詳細候補はuint64×2の16byteで、
Contextの表にkind・activation/cell identity・generation・要素/leaf/window・権限を持たせます。
世代の切り捨ては認めません。完了したP1を安全に表現できなければ、v1凍結前に別サイズを
承認します。無効refとGC rootはkernelが検査し、実行時pointerは保存形式に出しません。
root mapにはref・container・classの位置と要素descriptorを記載します。

SSA temp・ブロック引数は待ちをまたがないscratchです（SIR 5.1・10）。待ち後に必要な値は
frontが明示FrameVarにします。NBAや遅延呼び出しは自分の捕捉値を保ちます。resume位置・
呼び出し鎖・名前付きscope・保持する親はscratchとは別にkernelの寿命を持ちます。
将来のtier切り替えはdescriptor/版の一致が必要ですが、P2で切り替え実行は要求しません。

**代案：** ドメイン別に詰める、または現VMの「scalarを先、配列を後」のW4 vector配置
（660〜680行）を採用します。前者は対象別packingの検証が増え、後者はVMの都合が永続的な
境界になります。PERFORMANCEに沿って保守案を測ってから凍結します。
**影響：** SIR 3・4・5.1・7.4・8・11、ABI 3・4.3・6・8、automatic-capture/class-runtime案（2026-10-25に承認済み、実装は未完了）。

### D4. C境界を揃え、tier 1のC++直接呼び出しは保つ

付録Bの**A行は必要な操作に対応するC entryの候補**です。承認された方針に従い、
型付きサービスへ整理し、各行がどのサービスで満たされるか対応表を保ちます。
182候補の関数数・名前・prototypeは個別には未承認です。確定したC/C++の両経路は
同じkernel実装へ入ります。std型・例外・RTTI・VM Frame・SIR DesignはC境界に出さず、固定幅整数、
pointer/countのbyte・word span、Context所有の不透明ID、plain C構造体を使います。
結果bufferは呼び出し側所有です。借用viewの有効期限は呼び出し/指定checkpointまでと明記し、
後の確保の都合で暗黙に無効化しません。サービス境界・entry名・prototype・H/I例外（H：host/tier側に残す例外、I：公開inline実装を使う例外。どちらもP3で再確認）は実装前に別途レビューします。

- プロセス・activation：子/program登録、起動・final・終了報告、遅延driver、cancel・kill・解放、
  fork/join・scope/task unwind、flushしないjoin待ち、heap付きmonitor、override、file/global monitor。
- 時刻・終了・診断：checkpoint、overflow・resource/runtime error、error ID・位置・scope、
  終了理由/note、stack trace。
- 報告：deferred report/callのenqueue、捕捉引数の保持、実行/破棄/cancelの寿命。
  C callback typedefだけでは登録関数の不足を解決しません。
- システムタスク：Files・Output・Dump・Strings、format・scan・memory file・乱数、
  共通シグネチャ表で解決したtask/methodの引数束縛と書き戻し。
- オブジェクト：型layout、確保、安定cell、queue変更・copy/snapshot、root visitor/safepoint、
  monitor依存、借用read。
- out-of-lineの値ヘルパー：wide算術、実数/文字列変換、strength/UDP、表示などのC span適合関数。

2-dの判断を移すため、まだC++ APIにまとまっていない共有サービスとして、さらに
`activation_enter`・`activation_leave`・`activation_disable`・`activation_retain`・
`activation_release`・`ref_make`・`ref_read`・`ref_write`・`ref_schedule_nba`・`ref_validate`・
`fork_begin`・`join_wait`・`process_checkpoint`・`diagnostic_emit`・`task_invoke`・
`method_invoke`・`frame_layout_get`・`model_initialize`・`memory_file_read`・`memory_file_write`を提案します。typed ID・権限・捕捉・
effectを明示した要求/結果でkernelサービスを呼ぶのであり、C関数表の裏に別のbytecode
interpreterを置く案ではありません。frontが意味のdescriptorを渡し、tierは判断を再発明しません。

既存0.3のfield offsetと構造体配置を保ちます。互換な関数は末尾へ加えてminorを上げます。
monitor拡張も新構造体・新entryを使い、既存の値渡し構造体のfieldを同じABIで増やしません。
末尾にcapability/size queryを追加し、major一致・必要minor以上・必要機能の存在を確かめて
新fieldへ触れます。既存prototype・値/ref配置・calling convention・意味を変えるならmajor変更です。
11月7日の承認済み修正により、P2の間はABI 0.xを使います。P3で第2層がカーネルの関数表だけで小さなモデルを実行した時点でABI 1.0を宣言します。SIRの形式とABIは独立に版を管理します。

H行はP3でもC++ loader/driverやtier内に残し、生成resumeから呼びません。I行はABI 3節の
公開C++20 inline値演算を同じ実装のまま使います。表に理由とP3での再確認を記載し、
JIT採否前にも見直します。P1の実行操作をP4という理由だけで外しません。

**検討した代案**　P3の終了まで0.xを使う場合は、モデルを再生成する機会が増えます。11月7日の決定では、P3の途中で1.0を宣言するための実行試験を定めました。汎用request dispatcher一本の案はfieldを
減らせますが、別interpreter/命令契約を隠しやすいため、型付きのサービスentryを推奨します。
**影響：** ABI 2〜6・8・9、SIR 5・7・8、SYSTEM_TASKS・WAVEFORM・CODEGEN_SPEC。

### D5. switchだけでなく判断の責任を移す

2-dの責任分担を仕組みごとに承認します。frontは意味ID・捕捉・origin・位置/scope・
範囲・read/writeの由来を明示します。kernelは実行中のactivation・effect・待ち・状態と
エラーを持ち、valsemは値・添字・変換・文字列の参照意味を定めます。高速kernelをそれと比較します。
SIRの純粋なlayout/descriptor計算は共有できますが、kernel→sir依存は作りません。
front/loaderがplain kernel dataへ変換します。

**代案：** 現VMの判断をそのまま共通helper libraryにします。重複は減りますが、判断の
置き場所を正さず依存規則も壊しかねません。codegen→VM、kernel→slang/SIRにはしません。
**影響：** CLAUDEと2-dで列挙した各仕様の節。

### D6. 解析結果の別表

SIRの内容hash・formatVersion・解析schema版・対象/layout ID・pass/options hashに紐づく
不変の別表を推奨します。slotはSlotId、値や命令はbody種別/body ID/BlockId/TempId/
operand indexなど、scope付きのIDで引きます。文字列名で引きません。
proven-no-X/unknown、island所属、level順、可観測/force-preserve理由を別々に持ち、
根拠種別と生成側の版も記録します。欠落・古い表は**unknown**であり、最適化許可ではありません。
使用前にhash・ID範囲・型幅・依存順序を検査します。解析の事実をSIRには書きません。

P2はschema・失効規則・検証口とunknown/空fixtureを決め、アルゴリズムと計算はP3です。
**代案：** 巨大設計では疎なmapを使い、保存時はkey順に並べます。identity/unknown規則は同じです。
SIRを書き換えて解析の事実を埋める案は1節に反します。
**影響：** SIR 1・5.2、CODEGEN_SPEC static islands、ARCHITECTUREのanalysis。

### D7. P1との順序

A案はP1完了後にP2をすべて始めます。機能一覧が一度固まり変更の往復は減りますが、
parser・境界の不足が遅れて見つかり、P3着手が遅れる可能性があります。

**推奨のB案**は、棚卸し・schema検査・parser試作・共有サービスの計画をP1と並行します。
P1を優先しformatVersionは0を保ちます。P1でOp・型・kernel操作が増えるたびに更新し、
P1完了・残る意味修正の人の承認・全gate達成後にだけ凍結します。不足を早く見つける利点と、
繰り返しのschema変更・調整コストがあります。毎回の基準commit/hashを記録し、
現在の部分的な一覧でP2完了とはしません。

2026-10-24に人がB案を選びました。進め方とP2での凍結期限は承認済みです。
未確定と記した詳細契約は、実装前に後続レビューを行います。
**影響：** SIR 1・9・11の旧P1中の文法期限（2026-10-24にP2へ移動）、ABI 8、P1_SCOPE、README。

## 4. マイルストーンと完了条件

1. **M0：詳細契約のレビュー。** 方針と並行準備・P1後凍結の順序は2026-10-24に承認済みです。
   6節に残る文法/schema・API・参照配置・意味の判断をレビューし、仕様だけのOpとP1の
   未承認案を整合します。実装前に承認された方針を対象仕様へ反映し、詳細の未確定と区別します。
   方針の承認だけでM0完了とはしません。
2. **M1：実行できるOp/schema契約。** P1の全Op・型・task/methodのシグネチャとeffectを
   揃え、CIでenum・生成metadata・仕様表の集合一致と生成物の古さを検査します。
   Op不足/追加・待ち/型/シグネチャの誤り・古い別表をネガティブコントロールで拒否できることを示します。
3. **M2：パーサと正規テキスト。** SIR_SPEC 9の文法を確定し、parse直後にverifierを通します。
   **tests/dump_sirとtests/gates/p1_population.txtの全設計**でprint1→parse1→print1が
   byte単位で一致し、復元Designが検証を通ることを要求します。試行/成功/未対応/失敗を
   分け、未対応・失敗0件を完了条件にします。凍結前のP1追加も含めます。
   byte/ID/定数/NaN bit/符号付きzero/wide XZ・ブロック引数・scope・pattern・container・
   dumpvars表・不正/過大入力も検査します。すべて揃って`formatVersion()`を1にし、既存v0期待値を保ちます。
4. **M3：配置とABI。** frame/refのサイズ・整列・root/寿命・エラーを確定し、C++20 fixtureで
   offset・C callback・版不一致拒否・本物のkernelで小modelの停止/再開を検査します。
   これは境界fixtureで、P3のジェネレータではありません。VMの実行操作はすべてC表に対応するか、
   理由と次の確認時期のあるH/I例外をレビューします。P1完了時に付録Bを更新しC/C++経路を比較します。
5. **M4：意味の共有と回帰なし。** 2-dの独立判断をVMに残さず、承認された責任者と入口、
   行列とvalsem比較を持ちます。P1母集団・sv-tests・CTest・PerfCountの既存結果を保ちます。
   新テストは増やせますが、実装と同じコミットで既存期待値を直しません。全local_ciと外部gateを
   固定入力・オプション・ツール版で実行し、未対応を成功と数えません。**本ドキュメント作業では
   外部gateを再計測していません。**
6. **M5：P3へ渡す。** v1の基準のコミットを記録し（P1の完了をそこで判定する。または保守者がそれより前のコミットを指定した。2026-11-07に修正）、証拠をレビューしP2阻害事項0、版/capability検査が有効で、
   英日仕様が一致していること。Design・layout descriptor・任意の解析別表・kernel APIを渡し、
   第2のIRは渡しません。

これまで M6 に挙げていた人による仕様照合は、2026-11-22 に P4 の完了条件に移しました。
145 件の確認手順と P4 完了時の報告内容は [TEST_SUITE](../spec/TEST_SUITE.ja.md) に定めます。

速度は[PERFORMANCE 4・5](../spec/PERFORMANCE.ja.md)の現行基準で評価します。
PerfCount期待値と10%の回帰検査を保ち、期待値変更は別の承認済み変更にします。
実時間/RSSは5回の中央値、過去7夜の中央値をbaselineとし、15%の実時間/RSS・25%のbuild警告を
新しい合否条件に変えません。build/run/parseを分け、対象・コンパイラ・オプションを記録し、
機械の識別情報は記録しません。parserの起動コストを隠さず、compact配置は測定して比較します。

## 5. リスクと未確認事項

- P1完了時の `241e6aaf` を棚卸しの基準とします。その版にある命令と配置の網羅を確認し、最終条件を満たすまでformatVersionは0を保ちます。
- dump表省略・定数inlineのため、今のdumpだけを読む実装では不十分です。文字列の固定点だけで
  意味の一致を証明せず、metadata・実行・VCDも検査します。
- VMのref tagを偶然公開しません。automatic captureとclass runtimeの案は2026-10-25に承認済みですが、
  実装は未完了で、最終の意味・layoutは **not confirmed** です。承認とP1実装を確認してからtokenを凍結します。
- 診断・GC・cancelの移動で順序、報告の寿命、seed、out/ref、PerfCountが変わりえます。
  既存の行列を保ち、食い違いは期待値変更より先に調べます。
- 全real bitとWindows ABIの実行は **not confirmed** で、bit-pattern/MSVC fixtureで確認します。
  今回その検査を実行したとは主張しません。
- 呼び出し一覧は字句抽出と調査を基に既存コンパイラASTでも照合しましたが、将来の別名・macroを
  自動的に検出し続けるCI gateは **not confirmed** です。既存toolchainのASTかリポジトリ内検査器で
  凍結前に検査し、新しいanalyzerは承認なしに導入しません。
- 新しいベンチマーク、sv-tests、外部母集団の合格率は今回再計測していません。同等性の証拠ではありません。
- MLIR・LLVM FileCheck・parser framework・serialization libraryを含む依存や新しい道具の導入は
  別途人が決めます。推奨案はそれらを必要とせず、今回も導入していません。

## 6. 確定した事項

1. 形式 1 の文法とフィールド順、未知の版の拒否、形式 0 の診断表示、形式 1 の保存と再実行は SIR_SPEC 9 節と CLI に従います。
2. レコード、命令と呼び出しの定義を読み手・書き手・検証器が共有し、CI が仕様一覧とのずれを検出します。
3. 64 ビットターゲットでは 16 バイトセルを 8 バイト境界に配置します。管理参照の所有権、型、世代、書き込み権限は各サービスが検査します。ネット強度はネットサービスから取得します。
4. ABI 0.5 は 18 サービスを公開します。ホスト側またはインラインで行う操作ごとに、理由と P3 での確認箇所を記録しました。Windows AOT は MSVC でのロード・実行を確認してから有効にします。
5. 解析別表のキーは正準 SIR の SHA-256、生成元、配置、パスおよびオプションです。欠落・不一致の情報は unknown として扱います。
6. P3 は C++ 生成と解析アルゴリズムを担当します。より広いテストベンチ機能と 145 件の人による規格照合は P4、並列実行と埋め込みの拡張は P5 です。

## 当初の提案文書の検査記録

フェーズ変更の全local CIと明示的な期待値保護検査は[対応ノート](phase-renumbering.ja.md)に
記載しました。本提案はenumの124件と全Op名、英日272 API行・行番号・182追加entry名、
両EBNF、localリンク、スキップ対象不変、非公開pathの不在を検査しました。
既存コンパイラをbuild/devのcompile commandに従って
`-fsyntax-only -Xclang -ast-dump=json`で動かし、member/free-functionの参照も照合しました。
ID/statusの小さなアクセサ6行もその結果です。新しいcompilerは導入していません。
これは棚卸しを作る手順の確認で、提案中のparserやABIを実装・検証した記録ではありません。
提案コミットの変更は本ノートの英日2ファイルだけです。

## 付録A. Op全件

命令名と行の順序は`241e6aaf`の`ops.def`から生成します（170件）。他の欄は人が
管理する説明であり、生成された実行可能schemaではありません。保全した124件の
説明にあるSIR_SPEC節と数字のverifier行は`d915150`の時点です。後から追加した46件は
`241e6aaf`の検査関数を記載し、class命令はSIR_SPECのP1実行修正からリンクした
承認済みclass契約も参照します。旧型規則・共通検査・付録Bの再確認はP2に残ります。
一覧検査に通ることは、そのレビューの完了やSIR v1の凍結を意味しません。

2026-12-02 に、[P5.1 の連想配列の提案](p5-associative-arrays-proposal.ja.md)が認めるとおり、
`queue.erase` の後に 4 つの命令（`assoc.find`、`assoc.next`、`assoc.prev`、`assoc.erase`）を
形式 1 に足しました（174 件）。その行はこの提案を挙げます。
続いて、[P5.1 のクラスのハンドルの提案](p5-associative-class-handles-proposal.ja.md)から、`object.write` の後に `object.ref` を足しました（175 件）。
続いて、[P5.1 のエントリへの参照の提案](p5-associative-entry-references-proposal.ja.md)から、`assoc.erase` の前に `assoc.cell` を足しました（176 件）。
続いて、[P5.1 の process クラスの提案](p5-process-class-proposal.ja.md)から、`object.weak.clear` の後に 7 つの `process.*` の命令を足しました（183 件）。
続いて、[P5.1 のセマフォとメールボックスの提案](p5-semaphore-mailbox-proposal.ja.md)から、`process.srandom` の後に 8 つの `semaphore.*` と `mailbox.*` の命令を足しました（191 件）。
続いて、[P5.1 の動的なストリーミングの提案](p5-dynamic-streaming-proposal.ja.md)から `design.error`（192 件）、[P5.3 のランダム化の提案](p5-randomization-proposal.ja.md)から `object.randstate` と `object.randstate.set`（194 件）、[P5.3 の SIR の提案](p5-randomization-sir-proposal.ja.md)から `randomize` と `randomize.vars`（196 件）、RUNTIME_ABI 9.6 により `wait.dpi`（197 件）、[P5.4 のクロッキングブロックの提案](p5-clocking-vif-proposal.ja.md)から `clocking.drive`（198 件）を足しました。
P12 M1 で、行と分岐を計測する `code.hit` を追加しました（199 件）。
P12 M4 で式の計測に `code.expr` を、連想配列の既定値に `assoc.default` を追加し、202 件になりました。
2026-12-27 に、`process.srandom` の後に `process.suspend`、`process.suspend.other`、`process.resume` を足しました（209 件。SCHEDULER_SPEC.md の 10.6 節）。

result onlyは必要な文字列internや不変値の確保を含み、状態のある操作は個別に記載します。
待つ条件はこの命令が呼び出し元を止めるかを表します。constructorや非待機呼び出しは、
SIRの待ち境界にならずに呼び出し先を実行できます。
`python3 tools/sir_op_inventory.py --check`と
`python3 tools/sir_schema_drift.py --strict`で検査します。CIでstrictを有効にするのは
別の方針変更です。

| Op / テキスト名 | オペランド | 記載時点の型規則 | 終端 | 待つ条件 | 書くもの・副作用 | 契約・検査の入口 / 時点 |
| --- | --- | --- | --- | --- | --- | --- |
| `Load` / `load` | slot 範囲 | 結果＝slot範囲の値型 | いいえ | いいえ | slot の読み取り | 5.2; 1280 |
| `Store` / `store` | slot 範囲, 値 | 値が対象へ代入可能 | いいえ | いいえ | 即時の slot 更新 / NBA の予約 | 5.2; 1284 |
| `Nba` / `nba` | slot 範囲, 値 | 値が対象へ代入可能 | いいえ | いいえ | 即時の slot 更新 / NBA の予約 | 5.2; 1285 |
| `NbaDelay` / `nba.delay` | slot 範囲, 値, tick 数 | 値が対象へ代入可能、ticksは整数 | いいえ | いいえ | slot NBA の予約 | 5.2; 1293 |
| `NbaEvent` / `nba.event` | NBA配置 !nN, 型付き回数, 捕捉した値... | 有効な配置、整数の回数、捕捉値の型が配置と完全一致、processの書き込み範囲内 | いいえ | いいえ | イベント制御NBAを捕捉・登録、呼び出し元は続行 | 7.3; event-NBA contract; Verifier::checkInstr (241e6aaf) |
| `DriveDelay` / `drive.delay` | slot 範囲, 値, rise, fall, off | contのみ、対象と値とticksは整数 | いいえ | いいえ | 慣性遅延によるドライバ更新 | 5.4; 1303 |
| `DriveWholeDelay` / `drive.whole.delay` | slot 範囲, 値, 遅延, (slot 範囲, 値)... | contのみ、対象は種別nettypeで重ならない1要素ずつ、値はその型、ticksは整数 | いいえ | いいえ | ネット全体の慣性遅延による更新 | 5.4; SIR_SPEC.mdの3.6節 |
| `WritesBegin` / `writes.begin` | ["nba"[, 遅延]] | processかsubroutine、同じブロックに同じoperandの`writes.end`が必要、間に待ち、終端命令、別の印は不可 | いいえ | いいえ | `writes.end`までの書き込みを、イベント制御から見て1つの変化にする | 5.3; SCHEDULER_SPEC.mdの9.5節 |
| `WritesEnd` / `writes.end` | ["nba"[, 遅延]] | 直前の`writes.begin`を閉じる | いいえ | いいえ | `writes.begin`からの書き込みをイベント制御が見る | 5.3; SCHEDULER_SPEC.mdの9.5節 |
| `LoadElem` / `load.elem` | slot/frame 配列, 添字... | 次元ごとに整数添字1個、結果＝要素型 | いいえ | いいえ | 要素の読み取り / 既定値 | 5.3; 1314 |
| `StoreElem` / `store.elem` | slot/frame 配列, 添字..., 値 | 要素へ代入可能、整数添字、NBAはframe不可 | いいえ | いいえ | 即時の要素更新 / NBA の予約 | 5.3; 1315 |
| `NbaElem` / `nba.elem` | slot/frame 配列, 添字..., 値 | 要素へ代入可能、整数添字、NBAはframe不可 | いいえ | いいえ | 即時の要素更新 / NBA の予約 | 5.3; 1316 |
| `NbaElemDelay` / `nba.elem.delay` | slot 配列, 添字..., 値, tick 数 | 整数添字/ticks、値は要素へ代入可能 | いいえ | いいえ | 捕捉した要素への NBA | 5.3; 7.3; 1317 |
| `StoreBits` / `store.bits` | slot/frame, 添字..., 位置, 値 | 整数添字/位置、同じdomain、幅≦親、NBAはframe不可 | いいえ | いいえ | 範囲内 bit の即時更新 / NBA | 5.3; 1342 |
| `NbaBits` / `nba.bits` | slot/frame, 添字..., 位置, 値 | 整数添字/位置、同じdomain、幅≦親、NBAはframe不可 | いいえ | いいえ | 範囲内 bit の即時更新 / NBA | 5.3; 1343 |
| `NbaBitsDelay` / `nba.bits.delay` | slot, 添字..., 位置, 値, tick 数 | nba.bitsと同じ、ticksは整数 | いいえ | いいえ | 捕捉して範囲を制限した bit の NBA | 5.3; 7.3; 1344 |
| `Fload` / `fload` | frame | 結果と同じ型、scalarまたはref | いいえ | いいえ | frame の読み取り | 7.4; 1364 |
| `Fstore` / `fstore` | frame, 値 | scalar frame/refへ代入可能 | いいえ | いいえ | frame の値 | 7.4; 1370 |
| `RefMake` / `ref.make` | slot/frame, [添字...] | 結果はref、整数添字は0個か次元数、container対象は修飾 | いいえ | いいえ | 参照値 | 8; 1376 |
| `LoadRef` / `load.ref` | ref, [定数 leaf] | 結果は非void/非ref、修飾refは対象と同型、修飾containerにleaf不可 | いいえ | いいえ | 参照先の読み取り | 8; 1400 |
| `StoreRef` / `store.ref` | ref, [定数 leaf], 値 | 値operand、修飾refは対象と同型、非修飾の対象は実行時に表現 | いいえ | いいえ | 参照先の即時更新 / NBA の予約 | 8; 1401 |
| `NbaRef` / `nba.ref` | ref, [定数 leaf], 値 | 値operand、修飾refは対象と同型、非修飾の対象は実行時に表現 | いいえ | いいえ | 参照先の即時更新 / NBA の予約 | 8; 1402 |
| `LoadRefElem` / `load.ref.elem` | ref の frame 引数, 添字... | 次元数の整数添字、結果＝refの対象型 | いいえ | いいえ | 参照先要素の読み取り | 5.3; 8; 1418 |
| `StoreRefElem` / `store.ref.elem` | ref の frame 引数, 添字..., 値 | 次元数の整数添字、値operand（対象型への適合検査は不完全） | いいえ | いいえ | 参照先要素 | 5.3; 8; 1419 |
| `StoreRefBits` / `store.ref.bits` | ref の frame 引数, 添字..., 位置, 値 | 添字/位置/対象は整数、有効な親window、値operand（適合検査は不完全） | いいえ | いいえ | 参照先の範囲内 bit | 5.3; 8; 1420 |
| `ContainerNew` / `container.new` | サイズ, 初期化値 | 結果dynarray<!T>、sizeはs4<64>、初期値の要素は等価型 | いいえ | いいえ | 新しい独立した heap cell | 4.2.1; 5.8; 1188 |
| `ContainerCopy` / `container.copy` | container | 結果container、元と結果の要素が等価型 | いいえ | いいえ | 新しい独立した heap cell、コピー先の上限 | 5.8; 1189 |
| `ContainerSnapshot` / `container.snapshot` | container | 元と結果のcontainer型が一致 | いいえ | いいえ | 新しい独立した cell、実際のコピー元の上限 | 5.8; 1190 |
| `ContainerAssign` / `container.assign` | !T, 受け手の ref, コピー元 | ref<!T>、元の要素が等価型 | いいえ | いいえ | コピー元を評価した後の受け手の handle/cell | 5.8; 1230 |
| `ContainerPack` / `container.pack` | 要素値...（0 個も可） | 各値が結果containerの要素と等価型 | いいえ | いいえ | 新しい heap cell | 5.8; 1191 |
| `ContainerSize` / `container.size` | container | 結果i2<64> | いいえ | いいえ | 論理サイズの読み取り | 5.8; 1215 |
| `ContainerRead` / `container.read` | container, 添字 | 整数添字、結果＝要素型 | いいえ | いいえ | cell / 既定値の読み取り | 5.8; 1216 |
| `ContainerCell` / `container.cell` | !T, 受け手の ref, 添字 | ref<!T>と整数添字、結果は要素ref、入れ子なら修飾 | いいえ | いいえ | cell の同一性の読み取り | 5.8; 1229 |
| `ContainerWrite` / `container.write` | !T, 受け手の ref, 添字, 値 | ref<!T>と整数添字、要素が等価型 | いいえ | いいえ | 受け手の cell、変更通知 | 5.8; 1231 |
| `ContainerClear` / `container.clear` | !T, 受け手の ref | ref<!T> | いいえ | いいえ | 受け手の handle/cell | 5.8; 1232 |
| `ContainerSwapValues` / `container.swap.values` | container !T, receiver ref, first, second | ref<!T>、幅が正の整数添字2個 | いいえ | いいえ | cellのidentityを保って値を交換 | 5.8; Verifier::checkInstr (241e6aaf) |
| `QueueInsert` / `queue.insert` | queue !T, 受け手の ref, 添字, 値 | ref<!T>と整数添字、要素が等価型 | いいえ | いいえ | queue の構造・cell | 5.8; 1233 |
| `QueuePushFront` / `queue.push.front` | queue !T, 受け手の ref, 値 | ref<!T>、要素が等価型 | いいえ | いいえ | queue の構造・cell | 5.8; 1234 |
| `QueuePushBack` / `queue.push.back` | queue !T, 受け手の ref, 値 | ref<!T>、要素が等価型 | いいえ | いいえ | queue の構造・cell | 5.8; 1235 |
| `QueuePopFront` / `queue.pop.front` | queue !T, 受け手の ref | ref<!T>、結果＝要素型 | いいえ | いいえ | queue の構造・cell、結果 / 既定値 | 5.8; 1236 |
| `QueuePopBack` / `queue.pop.back` | queue !T, 受け手の ref | ref<!T>、結果＝要素型 | いいえ | いいえ | queue の構造・cell、結果 / 既定値 | 5.8; 1237 |
| `QueueErase` / `queue.erase` | queue !T, 受け手の ref, 添字 | ref<!T>と整数添字 | いいえ | いいえ | queue の構造・cell | 5.8; 1238 |
| `AssocFind` / `assoc.find` | 連想配列の値, キーの部分... | キーの部分は行のキーの部分と同じ型、結果 s2<64> | いいえ | いいえ | 結果のみ：要素の位置、なければ -1 | 5.8（P5.1）; Verifier::checkInstr、[P5.1 連想配列](p5-associative-arrays-proposal.ja.md) |
| `AssocNext` / `assoc.next` | 連想配列の値, キーの部分... | キーの部分は行のキーの部分と同じ型、結果 s2<64> | いいえ | いいえ | 結果のみ：キーより後の最初の要素の位置、なければ -1 | 5.8（P5.1）; Verifier::checkInstr、[P5.1 連想配列](p5-associative-arrays-proposal.ja.md) |
| `AssocPrev` / `assoc.prev` | 連想配列の値, キーの部分... | キーの部分は行のキーの部分と同じ型、結果 s2<64> | いいえ | いいえ | 結果のみ：キーより前の最後の要素の位置、なければ -1 | 5.8（P5.1）; Verifier::checkInstr、[P5.1 連想配列](p5-associative-arrays-proposal.ja.md) |
| `AssocCell` / `assoc.cell` | 連想配列 !T, 受け手の ref, キーの部分... | ref<!T>、キーの部分は行のキーの部分と同じ型、結果は要素についての container.cell と同じ、クラスの要素は不可 | いいえ | いいえ | 存在しないエントリを要素の既定値で作る。結果：その要素への参照 | 5.8（P5.1）; Verifier::checkInstr、[P5.1 エントリへの参照](p5-associative-entry-references-proposal.ja.md) |
| `AssocDefault` / `assoc.default` | 連想配列 !T, 受け手の ref, 要素またはなし | ref<!T>と、要素の値の型 | いいえ | いいえ | 配列を代入パターンの値とする。未登録のキーはその要素を、なければ行の既定値を読む | 4.3、5.8; Verifier::checkInstr、[ライブラリの書き方](uvm-library-forms-proposal.ja.md) |
| `AssocErase` / `assoc.erase` | 連想配列 !T, 受け手の ref, 位置 | ref<!T>と整数の位置 | いいえ | いいえ | その位置の要素を消す。ほかの位置では何もしない | 5.8（P5.1）; Verifier::checkInstr、[P5.1 連想配列](p5-associative-arrays-proposal.ja.md) |
| `Add` / `add` | x, y | operandと結果は同じ整数型または実数型 | いいえ | いいえ | 結果のみ | 5.2; 1450 |
| `Sub` / `sub` | x, y | operandと結果は同じ整数型または実数型 | いいえ | いいえ | 結果のみ | 5.2; 1451 |
| `Mul` / `mul` | x, y | operandと結果は同じ整数型または実数型 | いいえ | いいえ | 結果のみ | 5.2; 1452 |
| `Div` / `div` | x, y | operandと結果は同じ整数型または実数型 | いいえ | いいえ | 結果のみ | 5.2; 1453 |
| `Mod` / `mod` | x, y | operandと結果は同じ整数型 | いいえ | いいえ | 結果のみ | 5.2; 1466 |
| `Pow` / `pow` | 底, 指数 | 底と結果は同じ整数型、指数は任意の整数型、または全て同じ実数型 | いいえ | いいえ | 結果のみ | 5.2; 1458 |
| `Neg` / `neg` | x | operandと結果は同じ整数型または実数型 | いいえ | いいえ | 結果のみ | 5.2; 1474 |
| `Lt` / `lt` | x, y | operandは同じ整数/実数/string/chandle型、結果は同domainの1bit | いいえ | いいえ | 結果のみ | 5.2; 1483 |
| `Le` / `le` | x, y | operandは同じ整数/実数/string/chandle型、結果は同domainの1bit | いいえ | いいえ | 結果のみ | 5.2; 1484 |
| `Gt` / `gt` | x, y | operandは同じ整数/実数/string/chandle型、結果は同domainの1bit | いいえ | いいえ | 結果のみ | 5.2; 1485 |
| `Ge` / `ge` | x, y | operandは同じ整数/実数/string/chandle型、結果は同domainの1bit | いいえ | いいえ | 結果のみ | 5.2; 1486 |
| `Eq` / `eq` | x, y | operandは同じ整数/実数/string/chandle型、結果は同domainの1bit | いいえ | いいえ | 結果のみ | 5.2; 1487 |
| `Ne` / `ne` | x, y | operandは同じ整数/実数/string/chandle型、結果は同domainの1bit | いいえ | いいえ | 結果のみ | 5.2; 1488 |
| `Ceq` / `ceq` | x, y | operandは同じ整数型、結果は2値1bit | いいえ | いいえ | 結果のみ | 5.2; 1519 |
| `Cne` / `cne` | x, y | operandは同じ整数型、結果は2値1bit | いいえ | いいえ | 結果のみ | 5.2; 1520 |
| `Weq` / `weq` | x, y | operandは同じ整数型、結果は同domainの1bit | いいえ | いいえ | 結果のみ | 5.2; 1499 |
| `Wne` / `wne` | x, y | operandは同じ整数型、結果は同domainの1bit | いいえ | いいえ | 結果のみ | 5.2; 1500 |
| `MatchMask` / `match.mask` | x, y, casez/casex | operandは同じ整数型、結果は2値1bit | いいえ | いいえ | 結果のみ | 5.2; 1508 |
| `Lnot` / `lnot` | x | 入力は整数/実数/chandle、結果は入力と同domainの1bit | いいえ | いいえ | 結果のみ | 5.2; 1528 |
| `Land` / `land` | x, y | operandは整数/実数、結果1bit、入力のどちらかが4値なら4値 | いいえ | いいえ | 結果のみ | 5.2; 1546 |
| `Lor` / `lor` | x, y | operandは整数/実数、結果1bit、入力のどちらかが4値なら4値 | いいえ | いいえ | 結果のみ | 5.2; 1547 |
| `Limp` / `limp` | x, y | operandは整数/実数、結果1bit、入力のどちらかが4値なら4値 | いいえ | いいえ | 結果のみ | 5.2; 1548 |
| `Leqv` / `leqv` | x, y | operandは整数/実数、結果1bit、入力のどちらかが4値なら4値 | いいえ | いいえ | 結果のみ | 5.2; 1549 |
| `Truth` / `truth` | x | 入力は整数/実数/chandle、結果は入力と同domainの1bit | いいえ | いいえ | 結果のみ | 5.2; 1529 |
| `And` / `and` | x, y | operandと結果は同じ整数型 | いいえ | いいえ | 結果のみ | 5.2; 1467 |
| `Or` / `or` | x, y | operandと結果は同じ整数型 | いいえ | いいえ | 結果のみ | 5.2; 1468 |
| `Xor` / `xor` | x, y | operandと結果は同じ整数型 | いいえ | いいえ | 結果のみ | 5.2; 1469 |
| `Xnor` / `xnor` | x, y | operandと結果は同じ整数型 | いいえ | いいえ | 結果のみ | 5.2; 1470 |
| `Not` / `not` | x | operandと結果は同じ整数型 | いいえ | いいえ | 結果のみ | 5.2; 1479 |
| `Rand` / `rand` | x | 入力は整数、結果は同domainの1bit | いいえ | いいえ | 結果のみ | 5.2; 1536 |
| `Rnand` / `rnand` | x | 入力は整数、結果は同domainの1bit | いいえ | いいえ | 結果のみ | 5.2; 1537 |
| `Ror` / `ror` | x | 入力は整数、結果は同domainの1bit | いいえ | いいえ | 結果のみ | 5.2; 1538 |
| `Rnor` / `rnor` | x | 入力は整数、結果は同domainの1bit | いいえ | いいえ | 結果のみ | 5.2; 1539 |
| `Rxor` / `rxor` | x | 入力は整数、結果は同domainの1bit | いいえ | いいえ | 結果のみ | 5.2; 1540 |
| `Rxnor` / `rxnor` | x | 入力は整数、結果は同domainの1bit | いいえ | いいえ | 結果のみ | 5.2; 1541 |
| `Shl` / `shl` | x, 移動量 | xと結果は同じ整数型、移動量は整数 | いいえ | いいえ | 結果のみ | 5.2; 1558 |
| `Shr` / `shr` | x, 移動量 | xと結果は同じ整数型、移動量は整数 | いいえ | いいえ | 結果のみ | 5.2; 1559 |
| `Ashr` / `ashr` | x, 移動量 | xと結果は同じ整数型、移動量は整数 | いいえ | いいえ | 結果のみ | 5.2; 1560 |
| `Select` / `select` | 条件, x, y | 条件は1bit、両選択肢と結果は同じ非void型 | いいえ | いいえ | 結果のみ | 5.2; 1598 |
| `Bitsel` / `bitsel` | x, 添字 | operandは整数、結果はxと同domainの符号なし1bit | いいえ | いいえ | 結果のみ | 5.2; 1603 |
| `Partsel` / `partsel` | x, 定数位置 | 位置は既知の64bit以下の整数、範囲はx内、結果はxと同domainで符号なし | いいえ | いいえ | 結果のみ | 5.2; 1608 |
| `IdxPartsel` / `idxpartsel` | x, 位置 | operandは整数、結果はxと同domainの符号なし整数 | いいえ | いいえ | 結果のみ | 5.2; 1625 |
| `Concat` / `concat` | x...（1 個以上） | 全てstringならstring、整数なら結果は幅の和で符号なし、domainは入力の和集合 | いいえ | いいえ | 結果のみ | 5.2; 1630 |
| `Repl` / `repl` | 回数, x | 整数定数count>0、符号なし結果の幅=count*width(x)、または整数countとstringからstring | いいえ | いいえ | 結果のみ | 5.2; 1654 |
| `Zext` / `zext` | x | 同domainの整数、結果幅≧入力幅 | いいえ | いいえ | 結果のみ | 5.2; 1671 |
| `Sext` / `sext` | x | 同domainの整数、結果幅≧入力幅 | いいえ | いいえ | 結果のみ | 5.2; 1672 |
| `Trunc` / `trunc` | x | 同domainの整数、結果幅≦入力幅 | いいえ | いいえ | 結果のみ | 5.2; 1676 |
| `To2` / `to2` | x | 4値から同じ幅/符号の2値へ | いいえ | いいえ | 結果のみ | 5.2; 1680 |
| `To4` / `to4` | x | 2値整数から同じ幅/符号の4値へ | いいえ | いいえ | 結果のみ | 5.2; 1684 |
| `Itor` / `itor` | x | 整数からreal/shortrealへ | いいえ | いいえ | 結果のみ | 5.2; 1689 |
| `Rtoi` / `rtoi` | x | real/shortrealから整数へ | いいえ | いいえ | 結果のみ | 5.2; 1693 |
| `Rconv` / `rconv` | x | realとshortrealの間、同じ型への変換は不可 | いいえ | いいえ | 結果のみ | 5.2; 1697 |
| `Itos` / `itos` | x | 整数からstringへ | いいえ | いいえ | 結果のみ | 5.2; 1701 |
| `Stoi` / `stoi` | x | stringから整数へ | いいえ | いいえ | 結果のみ | 5.2; 1705 |
| `StrGet` / `str.get` | string, 添字 | 整数添字、結果は2値8bit | いいえ | いいえ | 結果のみ | 5.2; 1709 |
| `EventNew` / `event.new` | なし | 結果はevent型 | いいえ | いいえ | 新しい管理対象イベントを作成 | 7.4; automatic-capture contract 5/7; Verifier::checkInstr (241e6aaf) |
| `Trigger` / `trigger` | event の slot | slotにある1個のevent値 | いいえ | いいえ | 名前付き event の世代 | 5.2; 7.2; 1714 |
| `TriggerNb` / `trigger.nb` | event の slot, [tick 数] | event slot、任意の整数ticks | いいえ | いいえ | 名前付き event の世代の予約 | 5.2; 7.3; 1719 |
| `Disable` / `disable` | process/subroutine/text | 識別子種別を検査、verifierは旧text指定も許す | いいえ | いいえ | process/call の取消し | 5.2; 7.2; 1725 |
| `DisableFork` / `disable.fork` | なし | void | いいえ | いいえ | 子孫の取消し | 7.2; 7.5; 1730 |
| `ReportDefer` / `report.defer` | 構文, 内容, スコープ | 制約されたtext operand3個 | いいえ | いいえ | 保留 report queue | 5.2; 1844 |
| `ReportCall` / `report.call` | #0/final, 関数, 値... | function、input引数だけ、各値が代入可能 | いいえ | いいえ | 捕捉した遅延 call queue | 5.7; 1823 |
| `ReportCallNamed` / `report.call.named` | #0/final, assertion #N, function, 値... | 範囲内の静的identity、入力引数だけのwrapper関数、各値が引数へ代入可能 | いいえ | いいえ | assertionのidentityを付けた遅延呼び出しを捕捉 | 5.7; Verifier::checkInstr (241e6aaf) |
| `ReportCancel` / `report.cancel` | assertion #N | scope種別のidentityがnumScopes未満 | いいえ | いいえ | このassertionの未確定の呼び出しを取り消す | 5.7; Verifier::checkInstr (241e6aaf) |
| `CondX` / `cond.x` | if/?:/case, 生の整数条件 | 対象構文を表す文字列、幅が正の捕捉した整数値 | いいえ | いいえ | 任意のX/Z診断と計数、条件値は変えない | 5.2; CLI cond-x; Verifier::checkInstr (241e6aaf) |
| `Resolve` / `resolve` | net 種別, (値, strength1, strength0, [side])... | 結果4値、driverは同型、強度は定数0..7、任意のsideは2値で幅2*w | いいえ | いいえ | 結果のみ | 3.5; 5.2; 1564 |
| `StrengthLoad` / `strength.load` | 登録済みnetの範囲, [添字...], [位置] | strengthLoadShapeが範囲と結果を検査、選択子は幅が正の捕捉した整数 | いいえ | いいえ | netの完全な強度区間を読む | approved MOS/switch contract 7; Verifier::checkInstr (241e6aaf) |
| `StrengthDrive` / `strength.drive` | origin !dN, strength<1> | cont processが所有・宣言するprocess origin、捕捉したstrength<1> | いいえ | いいえ | 物理originの寄与を更新して解決 | approved MOS/switch contract 7; Verifier::checkInstr (241e6aaf) |
| `StrengthDriveDelay` / `strength.drive.delay` | origin !dN, strength<1>, rise, fall, off | strength.driveと同じ、捕捉した正規化済み整数遅延3個 | いいえ | いいえ | 慣性遅延による物理origin更新を予約 | approved MOS/switch contract 7; Verifier::checkInstr (241e6aaf) |
| `StrengthEdge` / `strength.edge` | edge !eN, 制御 | cont processが所有・宣言する条件付き非遅延edge、捕捉した1bit整数制御 | いいえ | いいえ | 受動edgeの導通状態を変更 | approved MOS/switch contract 7; Verifier::checkInstr (241e6aaf) |
| `StrengthEdgeDelay` / `strength.edge.delay` | edge !eN, 制御, on, off | 所有・宣言する条件付き遅延edge、捕捉した1bit制御と正規化済み整数遅延 | いいえ | いいえ | 受動edgeの導通更新を予約 | approved MOS/switch contract 7; Verifier::checkInstr (241e6aaf) |
| `StrengthMake` / `strength.make` | 4値の値, strength1, strength0, [side] | 結果strength<w>、入力幅w、定数の強度0..7、任意の2値sideの幅2w | いいえ | いいえ | 結果のみ | approved MOS/switch contract 7; Verifier::checkInstr (241e6aaf) |
| `StrengthValue` / `strength.value` | strength<w> | 結果は幅wの符号なし4値整数 | いいえ | いいえ | 完全な区間を4値に射影 | approved MOS/switch contract 7; Verifier::checkInstr (241e6aaf) |
| `StrengthMos` / `strength.mos` | MOSの種類, strength<w>, スカラー制御... | nmos/pmos/rnmos/rpmosは制御1個、cmos/rcmosは2個、入力と結果のstrength型が一致 | いいえ | いいえ | 結果のみ、完全な区間のMOS転送 | approved MOS/switch contract 7; Verifier::checkInstr (241e6aaf) |
| `Udp` / `udp` | UDP !T, 入力... | 組み合わせUDP表、各入力1bit、結果i4<1> | いいえ | いいえ | 結果のみ | 5.5; 1760 |
| `UdpSeq` / `udp.seq` | UDP !T, 状態, 前の入力..., 現在の入力... | 順序UDP表、stateと2*n個の1bit値、結果i4<1> | いいえ | いいえ | 結果のみ（状態は明示的に保存） | 5.5; 1761 |
| `OverrideStart` / `override.start` | assign/force, override プロセス, 対象... | 保持対象に印のある整数範囲、processはoverride | いいえ | いいえ | 保持の登録とプロセスの予約 | 5.6; 1786 |
| `OverrideStop` / `override.stop` | assign/force, 対象... | 保持対象に印のある整数範囲 | いいえ | いいえ | 保持の解除と復元 | 5.6; 1787 |
| `StoreOverride` / `store.override` | assign/force, slot 範囲, 値 | override process、整数値の幅＝範囲、writes内 | いいえ | いいえ | 保持対象の slot bit | 5.6; 1803 |
| `Strobe` / `strobe` | Postponed プロセス, [記述子] | postponed種別、任意の整数descriptor | いいえ | いいえ | Postponed の実行 / monitor 登録 | 7.1; 1747 |
| `Monitor` / `monitor` | Postponed プロセス, [記述子] | postponed種別、任意の整数descriptor | いいえ | いいえ | Postponed の実行 / monitor 登録 | 7.1; 1748 |
| `ScopeEnter` / `scope.enter` | スコープ #N, 終了 block | scope<numScopes、引数なしblock | いいえ | いいえ | 実行単位の記録 | 7.2; 1731 |
| `ScopeLeave` / `scope.leave` | スコープ #N | scope<numScopes | いいえ | いいえ | 実行単位の記録 | 7.2; 1736 |
| `DisableScope` / `disable.scope` | スコープ #N | scope<numScopes | いいえ | いいえ | 実行単位の巻き戻しと子孫の取消し | 7.2; 1737 |
| `DisableTask` / `disable.task` | task @N | task種別 | いいえ | いいえ | task の実行単位と子孫 | 7.2; 8; 1741 |
| `ActivationEnter` / `activation.enter` | 局所scope #N | Scopeオペランド、activation記述子は別に検査 | いいえ | いいえ | 字句的automatic scopeと実行中の所有者を開始 | 7.4/7.5; automatic-capture contract 7; Verifier::checkInstr (241e6aaf) |
| `ActivationLeave` / `activation.leave` | 局所scope #N | Scopeオペランド、activation記述子は別に検査 | いいえ | いいえ | 実行中の所有者を解放、保持されたcaptureは記憶域を生存させうる | 7.4/7.5; automatic-capture contract 7; Verifier::checkInstr (241e6aaf) |
| `Call` / `call` | サブルーチン, 引数... | guard/watch以外、mayWait=false、引数/方向/戻り型が一致 | いいえ | いいえ | callee の副作用、copy-out、任意の結果 | 8; 1863 |
| `Syscall` / `syscall` | $name, オペランド... | 名前の先頭は$、結果は任意、$monitor/$dumpvarsに追加制約、全taskの型検査はない | いいえ | いいえ | task 固有の I/O・状態・scheduler・heap・結果 | 5.2; SYSTEM_TASKS; 1877 |
| `FormatPattern` / `pattern.format` | !pN, named/positional, 値... | 有効なpattern木、payload形状が一致、結果string | いいえ | いいえ | 結果 / string の確保、heap の読み取り | 5.9; 1170 |
| `Builtin` / `builtin` | method 名, オペランド... | 空でないtext、結果は任意、methodごとの型検査はない | いいえ | いいえ | method 固有の結果 / string / event へのアクセス | 5.2; 8; 1906 |
| `Br` / `br` | block(引数...) | 引数個数/型がblockと一致 | はい | いいえ | block 引数の並列束縛 | 5.1; 7.2; 1910 |
| `BrIf` / `br.if` | 条件, 真の block(引数...), 偽の block(引数...) | 条件1bit、block引数が一致 | はい | いいえ | 選んだ block の並列束縛 | 5.1; 7.2; 1913 |
| `Ret` / `ret` | [値] | voidのprocess/taskは値なし、それ以外は戻り型に代入可能 | はい | いいえ | return / copy-out | 7.2; 8; 1920 |
| `WaitDelay` / `wait.delay` | tick 数, 継続先 | ticksは整数、継続blockは引数なし | はい | 停止しうる | 待機の登録 | 7.2; 1929 |
| `WaitEvent` / `wait.event` | slot/watch [iff guard]..., 継続先 | slot範囲または待ち元frameのwatch/guard、継続blockは引数なし | はい | 停止しうる | 混在する待機の登録 | 7.2; 1933 |
| `WaitCond` / `wait.cond` | guard, 継続先 | guardは待ち元frameを読み1bitを返す、継続blockは引数なし | はい | 偽なら | 偽の場合に monitor 登録 | 7.2; 1964 |
| `WaitNamed` / `wait.named` | event の slot, 継続先 | event slot、継続blockは引数なし | はい | 停止しうる | 名前付き event 待機の登録 | 7.2; 1973 |
| `WaitOrder` / `wait.order` | event の slot か event の値..., 成功の継続先, 失敗の継続先 | event は1つ以上、継続blockは引数なし | はい | 停止しうる | すべての event の名前付き待機の登録 | 7.2 |
| `Fork` / `fork` | 子プロセス..., join 種別, 継続先 | 子は呼出元が所有、join/join_any/join_none、継続blockは引数なし | はい | join_none以外。直ちに完了する場合もある | 子と join 状態 | 7.2; 7.5; 1979 |
| `WaitExpect` / `wait.expect` | assertion の site, （ローカル変数, 値）..., 成功の継続先, 失敗の継続先, 結果がない場合の継続先 | `expect` のプロパティの site、各値はそのローカル変数の型、継続blockは引数なし | はい | 停止しうる | プロパティの試行の開始と、終わりを待つ登録 | 5.12; 7.2 |
| `WaitFork` / `wait.fork` | 継続先 | 継続blockは引数なし | はい | 生きた直接の子があれば | join 状態 | 7.2; 7.5; 2001 |
| `CallTask` / `call.task` | task, 引数..., 継続先 | taskはmayWait=true、引数一致、継続blockは引数なし | はい | 停止しうる | call frame と callee の副作用 | 7.2; 8; 2005 |
| `DefaultInit` / `default.init` | なし | 幅が正の4値整数の結果 | いいえ | いいえ | 選択されたソース初期化方針を新しく評価 | 3.3; CLI init-values; Verifier::checkInstr (241e6aaf) |
| `NbaRefDelay` / `nba.ref.delay` | ref, [定数leaf], 値, 遅延 | 非負uint32のleaf、通常の非event値、整数遅延、型付きcontainer/class対象はleafなしで一致 | いいえ | いいえ | 参照の対象と値を遅延NBA用に捕捉 | 5.3/8; Verifier::checkInstr (241e6aaf) |
| `NbaRefElemDelay` / `nba.ref.elem.delay` | ref frame配列, 添字..., 値, 遅延 | 次元ごとに整数添字1個、配列全体のref、非event要素へ代入可能、整数遅延 | いいえ | いいえ | 選択した参照要素を遅延NBA用に捕捉 | 5.3/8; Verifier::checkInstr (241e6aaf) |
| `NbaRefBitsDelay` / `nba.ref.bits.delay` | ref frame, [添字...], 位置, 値, 遅延 | 整数の選択子と遅延、有効な親範囲、対象と同じdomainで幅以下の整数値 | いいえ | いいえ | 範囲を制限した参照bitを遅延NBA用に捕捉 | 5.3/8; Verifier::checkInstr (241e6aaf) |
| `NbaRefElem` / `nba.ref.elem` | ref frame配列, 添字..., 値 | 次元ごとに整数添字1個、配列全体のref、非event要素へ代入可能 | いいえ | いいえ | 選択した参照要素をNBA用に捕捉 | 5.3/8; Verifier::checkInstr (241e6aaf) |
| `NbaRefBits` / `nba.ref.bits` | ref frame, [添字...], 位置, 値 | 整数の選択子、有効な親範囲、対象と同じdomainで幅以下の整数値 | いいえ | いいえ | 範囲を制限した参照bitをNBA用に捕捉 | 5.3/8; Verifier::checkInstr (241e6aaf) |
| `NbaStrChar` / `nba.str.char` | string変数slot/ref frame, [添字...], 文字の添字, byte | 次元と文字ごとに整数添字1個、8bit整数のbyte | いいえ | いいえ | NBA適用時に保持しているstringへ書く | 5.3; SCHEDULER_SPEC 13; Verifier::checkInstr (241e6aaf) |
| `NbaStrCharDelay` / `nba.str.char.delay` | string変数slot/ref frame, [添字...], 文字の添字, byte, 遅延 | nba.str.charと同じ、整数遅延 | いいえ | いいえ | 遅延NBAの適用時に保持しているstringへ書く | 5.3; SCHEDULER_SPEC 13; Verifier::checkInstr (241e6aaf) |
| `ObjectNew` / `object.new` | constructor実引数... | 具象の非weak classの結果、constructor wrapperと引数の形・型が一致 | いいえ | いいえ | objectを確保し段階付きconstructorを実行 | approved class contract 1/3; verifyObjectInstruction (241e6aaf) |
| `ObjectCopy` / `object.copy` | class値 | 入力と結果の静的class viewが一致 | いいえ | いいえ | 異なるidentityの浅いコピーを確保 | approved class contract 4; verifyObjectInstruction (241e6aaf) |
| `ObjectView` / `object.view` | class値 | 代入互換な型付きclassの結果 | いいえ | いいえ | 同じobjectのviewを結果にする | approved class contract 5; verifyObjectInstruction (241e6aaf) |
| `ObjectCastCheck` / `object.cast.check` | class !cN, class値/literal null | 有効な変換先class、結果u2<1> | いいえ | いいえ | 実行時のcast互換性の結果 | approved class contract 5; verifyObjectInstruction (241e6aaf) |
| `ObjectCast` / `object.cast` | class値/literal null | 型付きclassの結果 | いいえ | いいえ | 実行時cast、失敗時はnull | approved class contract 5; verifyObjectInstruction (241e6aaf) |
| `ObjectCastRequired` / `object.cast.required` | class値/literal null | 型付きclassの結果 | いいえ | いいえ | 実行時cast、失敗時はdesign実行時エラー | approved class contract 5; verifyObjectInstruction (241e6aaf) |
| `ObjectId` / `object.id` | class値 | 結果u2<64> | いいえ | いいえ | objectのidentityを読む | approved class contract 1; verifyObjectInstruction (241e6aaf) |
| `ObjectSeed` / `object.seed` | class値, seed | 捕捉したseedはu2<32> | いいえ | いいえ | objectの乱数状態を再seed | approved class contract 9; verifyObjectInstruction (241e6aaf) |
| `ObjectRead` / `object.read` | class field !cN.fieldK, receiver, 添字... | 互換なreceiver、次元ごとに整数添字1個、結果はfield型と完全一致 | いいえ | いいえ | propertyの読み取り / 無効添字の既定値 | approved class contract 6; verifyObjectInstruction (241e6aaf) |
| `ObjectWrite` / `object.write` | class field !cN.fieldK, receiver, 添字..., 値 | 互換なreceiver、次元ごとに整数添字1個、値はfield型と完全一致、非const field | いいえ | いいえ | 共通object heapを通じてpropertyを更新 | approved class contract 6; verifyObjectInstruction (241e6aaf) |
| `ObjectRef` / `object.ref` | class field !cN.fieldK, receiver | 互換なreceiver、固定の次元を持たない非constのコンテナ・整数・real・文字列のfield、結果はコンテナならref<!T>でほかは`ref`、コンテナの受け手、load.ref、call・object.call・object.call.directの実引数にだけ使う | いいえ | いいえ | 結果のみ：fieldのコンテナのセル参照 | 5.8（P5.1）; verifyObjectInstruction、[P5.1 クラスのハンドル](p5-associative-class-handles-proposal.ja.md) |
| `ObjectInit` / `object.init` | class field !cN.fieldK, 平坦化した値... | 自身のconstructorだけ、宣言順の全field要素、field型と完全一致 | いいえ | いいえ | 暗黙のreceiverの特権的なproperty初期化 | approved class contract 3; verifyObjectInstruction (241e6aaf) |
| `ObjectStageBegin` / `object.stage.begin` | なし | 自身のconstructor呼び出し、構築順序は別に検査 | いいえ | いいえ | 直接の基底構築後に自身のconstructor段階を開始 | approved class contract 3; verifyObjectInstruction (241e6aaf) |
| `ObjectStageBody` / `object.stage.body` | なし | 自身のconstructor呼び出し、構築順序は別に検査 | いいえ | いいえ | 宣言初期化からconstructor本体へ進める | approved class contract 3; verifyObjectInstruction (241e6aaf) |
| `ObjectStageEnd` / `object.stage.end` | なし | 自身のconstructor呼び出し、構築順序は別に検査 | いいえ | いいえ | 自身のconstructor段階を完了 | approved class contract 3; verifyObjectInstruction (241e6aaf) |
| `ObjectBaseInit` / `object.base.init` | 直接の基底constructorの実引数... | 直接の基底を持つ自身のconstructor、基底wrapperの引数が一致 | いいえ | いいえ | 暗黙のreceiver上で直接の基底を構築 | approved class contract 3; verifyObjectInstruction (241e6aaf) |
| `ObjectCall` / `object.call` | virtual slot !vN, receiver, 実引数... | slotがreceiver viewに属する、非待機形式、署名と結果・値/記憶域の形式が一致 | いいえ | いいえ | virtual methodの副作用と任意の結果 | approved class contract 5/6; verifyObjectInstruction (241e6aaf) |
| `ObjectCallDirect` / `object.call.direct` | method @N, receiver, 実引数... | receiverと互換なinstance method、非待機形式、署名と結果・引数形式が一致 | いいえ | いいえ | 直接methodの副作用と任意の結果 | approved class contract 5/6; verifyObjectInstruction (241e6aaf) |
| `ObjectCallTask` / `object.call.task` | virtual slot !vN, receiver, 実引数..., 継続先 | receiver view内のtask slot、引数一致、void結果、引数なしの継続先 | はい | 停止しうる | 保持するtask呼び出し、呼び出し先の副作用と継続 | approved class contract 5/6; verifyObjectInstruction (241e6aaf) |
| `ObjectCallTaskDirect` / `object.call.task.direct` | method @N, receiver, 実引数..., 継続先 | 互換なinstance task、引数一致、void結果、引数なしの継続先 | はい | 停止しうる | 保持する直接task呼び出し、呼び出し先の副作用と継続 | approved class contract 5/6; verifyObjectInstruction (241e6aaf) |
| `ObjectWeakNew` / `object.weak.new` | 対象class値/literal null | 具象のweak classの結果、宣言されたweak対象へ代入互換 | いいえ | いいえ | 対象への強い辺を持たないweak wrapperを確保 | approved class contract 8; verifyObjectInstruction (241e6aaf) |
| `ObjectWeakLock` / `object.weak.lock` | weak class値 | weak記述子、結果は宣言された対象class viewと完全一致 | いいえ | いいえ | 生存する対象を昇格、またはnullを返す | approved class contract 8; verifyObjectInstruction (241e6aaf) |
| `ObjectWeakClear` / `object.weak.clear` | weak class値 | weak記述子 | いいえ | いいえ | weakの対象を消去 | approved class contract 8; verifyObjectInstruction (241e6aaf) |
| `ProcessSelf` / `process.self` | なし | 結果：process クラスのハンドル | いいえ | いいえ | 結果：実行中のプロセスのハンドル、プロセスの外では null | 7.7（P5.1）; Verifier::checkInstr、[P5.1 process クラス](p5-process-class-proposal.ja.md) |
| `ProcessStatus` / `process.status` | process のハンドル | 結果 s2<32> | いいえ | いいえ | 結果のみ：規格の列挙での状態の位置 | 7.7（P5.1）; Verifier::checkInstr、[P5.1 process クラス](p5-process-class-proposal.ja.md) |
| `ProcessKill` / `process.kill` | process のハンドル | process クラスのハンドル | いいえ | いいえ | プロセスとその子孫を終わらせる | 7.7（P5.1）; Verifier::checkInstr、[P5.1 process クラス](p5-process-class-proposal.ja.md) |
| `ProcessAwait` / `process.await` | process のハンドル, 続きのブロック | process クラスのハンドル | はい | はい | プロセスが終わるまで待つ | 7.7（P5.1）; Verifier::checkInstr、[P5.1 process クラス](p5-process-class-proposal.ja.md) |
| `ProcessRandstate` / `process.randstate` | process のハンドル | 結果 string | いいえ | いいえ | 結果のみ：生成器の状態 | 7.7（P5.1）; Verifier::checkInstr、[P5.1 process クラス](p5-process-class-proposal.ja.md) |
| `ProcessRandstateSet` / `process.randstate.set` | process のハンドル, string | string のオペランド | いいえ | いいえ | 生成器の状態を設定する | 7.7（P5.1）; Verifier::checkInstr、[P5.1 process クラス](p5-process-class-proposal.ja.md) |
| `ProcessSrandom` / `process.srandom` | process のハンドル, seed | i2<32> の seed | いいえ | いいえ | seed から生成器の状態を設定する | 7.7（P5.1）; Verifier::checkInstr、[P5.1 process クラス](p5-process-class-proposal.ja.md) |
| `ProcessSuspend` / `process.suspend` | process のハンドル, 続きのブロック | process クラスのハンドル | はい | はい | プロセスを一時停止する。実行中のプロセス自身なら待つ | 7.7（P5.1）; Verifier::checkInstr、SCHEDULER_SPEC.md の 10.6 節 |
| `ProcessSuspendOther` / `process.suspend.other` | process のハンドル | process クラスのハンドル | いいえ | いいえ | 別のプロセスを一時停止する | 7.7（P5.1）; Verifier::checkInstr、SCHEDULER_SPEC.md の 10.6 節 |
| `ProcessResume` / `process.resume` | process のハンドル | process クラスのハンドル | いいえ | いいえ | プロセスを再開する | 7.7（P5.1）; Verifier::checkInstr、SCHEDULER_SPEC.md の 10.6 節 |
| `SemaphoreNew` / `semaphore.new` | セマフォのハンドル, s2<32> の鍵 | std::semaphore のハンドル | いいえ | いいえ | 新しいセマフォの鍵を設定する | 7.8（P5.1）; Verifier::checkInstr、[P5.1 セマフォとメールボックス](p5-semaphore-mailbox-proposal.ja.md) |
| `SemaphorePut` / `semaphore.put` | セマフォのハンドル, s2<32> n | std::semaphore のハンドル | いいえ | いいえ | n 個の鍵を返し、待つ get を順に満たす | 7.8（P5.1）; Verifier::checkInstr、[P5.1 セマフォとメールボックス](p5-semaphore-mailbox-proposal.ja.md) |
| `SemaphoreTryget` / `semaphore.tryget` | セマフォのハンドル, s2<32> n | 結果 s2<32> | いいえ | いいえ | 鍵があり待つ get がなければ取って 1、そうでなければ 0 | 7.8（P5.1）; Verifier::checkInstr、[P5.1 セマフォとメールボックス](p5-semaphore-mailbox-proposal.ja.md) |
| `SemaphoreGet` / `semaphore.get` | セマフォのハンドル, s2<32> n, 続きのブロック | std::semaphore のハンドル | はい | はい | 先入れ先出しの順に n 個の鍵が渡されるまで待つ | 7.8（P5.1）; Verifier::checkInstr、[P5.1 セマフォとメールボックス](p5-semaphore-mailbox-proposal.ja.md) |
| `MailboxNew` / `mailbox.new` | メールボックスのハンドル, s2<32> の上限 | std::mailbox#(T) のハンドル | いいえ | いいえ | 新しいメールボックスの上限を設定する | 7.8（P5.1）; Verifier::checkInstr、[P5.1 セマフォとメールボックス](p5-semaphore-mailbox-proposal.ja.md) |
| `MailboxBound` / `mailbox.bound` | メールボックスのハンドル | 結果 s2<32> | いいえ | いいえ | 結果のみ：上限 | 7.8（P5.1）; Verifier::checkInstr、[P5.1 セマフォとメールボックス](p5-semaphore-mailbox-proposal.ja.md) |
| `MailboxWait` / `mailbox.wait` | メールボックスのハンドル, 続きのブロック | std::mailbox#(T) のハンドル | はい | はい | 次の mailbox.notify まで待つ | 7.8（P5.1）; Verifier::checkInstr、[P5.1 セマフォとメールボックス](p5-semaphore-mailbox-proposal.ja.md) |
| `MailboxNotify` / `mailbox.notify` | メールボックスのハンドル | std::mailbox#(T) のハンドル | いいえ | いいえ | それを待つプロセスを起こす | 7.8（P5.1）; Verifier::checkInstr、[P5.1 セマフォとメールボックス](p5-semaphore-mailbox-proposal.ja.md) |
| `DesignError` / `design.error` | エラーの文言 | なし | いいえ | いいえ | その位置での設計のエラーで実行を終える | 5.10（P5.1）; Verifier::checkInstr、[P5.1 動的なストリーミング](p5-dynamic-streaming-proposal.ja.md) |
| `ObjectRandstate` / `object.randstate` | クラスの値 | 文字列 | いいえ | いいえ | オブジェクトの生成器の状態、16 桁の小文字の 16 進 | RANDOMIZE_SPEC（P5.3）; checkClassInstr、[P5.3 ランダム化](p5-randomization-proposal.ja.md) |
| `ObjectRandstateSet` / `object.randstate.set` | クラスの値、文字列 | なし | いいえ | いいえ | そのような文字列から状態を設定する。ほかのものなら警告して保つ | RANDOMIZE_SPEC（P5.3）; checkClassInstr、[P5.3 ランダム化](p5-randomization-proposal.ja.md) |
| `ObjectElementMode` / `object.elementmode` | 要素のモードを持つランダムな配列のclass field !cN.fieldK、classの値、添字... | 次元または位置ごとにs4<64>の添字1個。結果はu2<1> | いいえ | いいえ | 1つの要素のモードを読む（18.8） | 5.11「要素のモード」; elementModeIndices（src/sir/classes.cpp） |
| `ObjectElementModeSet` / `object.elementmode.set` | class field !cN.fieldK、classの値、モード、添字... | モードはu2<1>。次元または位置ごとにs4<64>の添字を高々1個 | いいえ | いいえ | 添字の下の要素のモードを設定する。添字がなければ全要素を配列のモードにする | 5.11「要素のモード」; elementModeIndices（src/sir/classes.cpp） |
| `ObjectElementModeResize` / `object.elementmode.resize` | 動的配列のclass field !cN.fieldK、classの値、新しい大きさ、要素が残るか | 大きさはu2<64>、フラグはu2<1> | いいえ | いいえ | `new[]` が別の大きさの配列を格納する前にモードを合わせる | 5.11「要素のモード」; elementModeIndices（src/sir/classes.cpp） |
| `Randomize` / `randomize` | 制約の集合（`!kN` か `!k-`）、クラスの値、状態の値 | s2<32> | いいえ | いいえ | オブジェクトの動的なクラスをその場の集合とともにランダム化する。1、または変えずに 0 | 5.11（P5.3）; Verifier::checkInstr、[P5.3 SIR](p5-randomization-sir-proposal.ja.md) |
| `RandomizeVars` / `randomize.vars` | 変数の集合、参照、状態の値 | s2<32> | いいえ | いいえ | 参照する変数の `std::randomize` | 5.11（P5.3）; Verifier::checkInstr、[P5.3 SIR](p5-randomization-sir-proposal.ja.md) |
| `WaitDpi` / `wait.dpi` | DPI 呼び出しの引数、続き | context タスクのシグネチャとスコープ、引数のない続き | はい | ありえる | 外部タスク、export した SV 本体、出力の書き戻し | 7.2 と RUNTIME_ABI 9.6 |
| `ClockingDrive` / `clocking.drive` | ブロックのイベントのスロット、出力の番号、値、回数[、位置] | 出力のドメインの整数の値、u2<32> の番号、u2<64> の回数 | いいえ | いいえ | 同期駆動。カーネルが Re-NBA で出力を更新する | 5.13（P5.4）; Verifier::checkInstr、[P5.4 クロッキングブロック](p5-clocking-vif-proposal.ja.md) |
| `CodeHit` / `code.hit` | 計測点、または真と偽の計測点と条件 | 番号は u2<32> の定数、条件は 1 ビットの整数 | いいえ | いいえ | Context のカウンタを飽和加算。条件が不明なら両方を数える | SIR_SPEC 形式 1（P12 M1） |
| `CodeExpr` / `code.expr` | 式の番号、各項の真偽値 | 番号は u2<32> の定数、各項は 1 ビットの整数 | いいえ | いいえ | カーネルが各項を分類し、計測対象の項ごとに 1 つのカウンタを飽和加算 | SIR_SPEC 形式 1（P12 M4） |

## 付録B. カーネルAPI全件と追加案

272種類のAPI参照です。関数は、この提案のコミットdfd5f7c2のsrc/vm/vm.cppのもので、行番号の代わりに書きます。`tools/sir_api_inventory.py`が関数を求め、各参照と関数がsrc/vm/に今もあるかを確かめます。A= P3前にレビュー済みサービスで満たす操作の候補（公開関数一覧の承認ではない）、H= host/tier内部に残しP3で再確認する例外、I= 公開inline実装を使いP3で再確認する例外、existing= 現存C entryです。Aは182行（現存サービスの部分的な不足3件を含む）、Hは19行、Iは59行、完全対応は12行です。Hのstack/counterは生成コードの停止・stack検査を省く許可ではなく、D4のprocess_checkpointで実施します。行番号はすべてsrc/vm/のファイルです。追加関数は元のC++ signatureをそのまま公開せず、C互換viewへ適合します。関数名と行番号は英語正本と同一です。

| C++ API参照 | dfd5f7c2のvm.cppの関数 | ABI 0.3の対応／不足する群 | 追加entry案または例外の理由 |
| --- | --- | --- | --- |
| `counters_.add` | `Interpreter::run` | なし。基盤（ABI 3/5/9、4.2の群ではない） | H: P3でもhost loader/driverかtier内計数。生成resumeからは呼ばない |
| `counters_.increment` | `Interpreter::run`, `Interpreter::evalCond`, `Interpreter::evalIff`, `Interpreter::evalWatch`, `Interpreter::deferredCall`, `Interpreter::resume` | なし。基盤（ABI 3/5/9、4.2の群ではない） | H: P3でもhost loader/driverかtier内計数。生成resumeからは呼ばない |
| `ctx.counters` | `Interpreter::Interpreter` | なし。基盤（ABI 3/5/9、4.2の群ではない） | H: P3でもhost loader/driverかtier内計数。生成resumeからは呼ばない |
| `ctx.dump` | `Interpreter::Interpreter` | なし。基盤（ABI 3/5/9、4.2の群ではない） | H: P3でもhost loader/driverかtier内計数。生成resumeからは呼ばない |
| `ctx.files` | `Interpreter::Interpreter` | なし。基盤（ABI 3/5/9、4.2の群ではない） | H: P3でもhost loader/driverかtier内計数。生成resumeからは呼ばない |
| `ctx.heap` | `Interpreter::Interpreter` | なし。基盤（ABI 3/5/9、4.2の群ではない） | H: P3でもhost loader/driverかtier内計数。生成resumeからは呼ばない |
| `ctx.output` | `Interpreter::Interpreter` | なし。基盤（ABI 3/5/9、4.2の群ではない） | H: P3でもhost loader/driverかtier内計数。生成resumeからは呼ばない |
| `ctx.randomSeed` | `Interpreter::Interpreter` | なし。基盤（ABI 3/5/9、4.2の群ではない） | H: P3でもhost loader/driverかtier内計数。生成resumeからは呼ばない |
| `ctx.scheduler` | `Interpreter::Interpreter` | なし。基盤（ABI 3/5/9、4.2の群ではない） | H: P3でもhost loader/driverかtier内計数。生成resumeからは呼ばない |
| `ctx.stack` | `Interpreter::Interpreter` | なし。基盤（ABI 3/5/9、4.2の群ではない） | H: P3でもhost loader/driverかtier内計数。生成resumeからは呼ばない |
| `ctx.store` | `Interpreter::Interpreter` | なし。基盤（ABI 3/5/9、4.2の群ではない） | H: P3でもhost loader/driverかtier内計数。生成resumeからは呼ばない |
| `ctx.strings` | `Interpreter::Interpreter` | なし。基盤（ABI 3/5/9、4.2の群ではない） | H: P3でもhost loader/driverかtier内計数。生成resumeからは呼ばない |
| `dump_.all` | `Interpreter::syscall` | なし。システムタスク | A: `dump_all` |
| `dump_.file` | `Interpreter::syscall` | なし。システムタスク | A: `dump_file` |
| `dump_.finish` | `Interpreter::run` | なし。システムタスク | A: `dump_finish` |
| `dump_.flush` | `Interpreter::syscall` | なし。システムタスク | A: `dump_flush` |
| `dump_.limit` | `Interpreter::syscall` | なし。システムタスク | A: `dump_limit` |
| `dump_.off` | `Interpreter::syscall` | なし。システムタスク | A: `dump_off` |
| `dump_.on` | `Interpreter::syscall` | なし。システムタスク | A: `dump_on` |
| `dump_.setup` | `Interpreter::run` | なし。システムタスク | A: `dump_setup` |
| `dump_.vars` | `Interpreter::syscall` | なし。システムタスク | A: `dump_vars` |
| `files_.atEnd` | `Interpreter::syscall` | なし。システムタスク | A: `files_at_end` |
| `files_.close` | `Interpreter::syscall` | なし。システムタスク | A: `files_close` |
| `files_.error` | `Interpreter::syscall` | なし。システムタスク | A: `files_error` |
| `files_.flush` | `Interpreter::syscall` | なし。システムタスク | A: `files_flush` |
| `files_.flushAll` | `Interpreter::syscall` | なし。システムタスク | A: `files_flush_all` |
| `files_.getChar` | `Interpreter::syscall` | なし。システムタスク | A: `files_get_char` |
| `files_.openFd` | `Interpreter::syscall` | なし。システムタスク | A: `files_open_fd` |
| `files_.openMcd` | `Interpreter::syscall` | なし。システムタスク | A: `files_open_mcd` |
| `files_.readBytes` | `Interpreter::syscall` | なし。システムタスク | A: `files_read_bytes` |
| `files_.readLine` | `Interpreter::syscall` | なし。システムタスク | A: `files_read_line` |
| `files_.scan` | `Interpreter::syscall` | なし。システムタスク | A: `files_scan` |
| `files_.seek` | `Interpreter::syscall` | なし。システムタスク | A: `files_seek` |
| `files_.targets` | `Interpreter::fileTargets` | なし。システムタスク | A: `files_targets` |
| `files_.tell` | `Interpreter::syscall` | なし。システムタスク | A: `files_tell` |
| `files_.ungetChar` | `Interpreter::syscall` | なし。システムタスク | A: `files_unget_char` |
| `files_.write` | `Interpreter::syscall` | なし。システムタスク | A: `files_write` |
| `heap_.actualType` | `Interpreter::valueHeapType` | なし。オブジェクト | A: `heap_actual_type` |
| `heap.addLayout` | `HeapPlan::compile` | なし。オブジェクト | A: `heap_add_layout` |
| `heap.addType` | `HeapPlan::compile` | なし。オブジェクト | A: `heap_add_type` |
| `heap_.cell` | `Interpreter::executeContainer` | なし。オブジェクト | A: `heap_cell` |
| `heap_.clear` | `Interpreter::executeContainer` | なし。オブジェクト | A: `heap_clear` |
| `heap_.collect` | `Interpreter::collectRoots` | なし。オブジェクト | A: `heap_collect` |
| `heap_.construct` | `Interpreter::executeContainer` | なし。オブジェクト | A: `heap_construct` |
| `heap_.copy` | `Interpreter::executeContainer` | なし。オブジェクト | A: `heap_copy` |
| `heap_.describeType` | `Interpreter::executeContainer` | なし。オブジェクト | A: `heap_describe_type` |
| `heap_.describeWord` | `Interpreter::receiverType` | なし。オブジェクト | A: `heap_describe_word` |
| `heap_.erase` | `Interpreter::executeContainer` | なし。オブジェクト | A: `heap_erase` |
| `heap_.fromValues` | `Interpreter::executeContainer` | なし。オブジェクト | A: `heap_from_values` |
| `heap_.insert` | `Interpreter::executeContainer` | なし。オブジェクト | A: `heap_insert` |
| `heap_.memoryResource` | `Interpreter::executePattern` | なし。オブジェクト | A: `heap_memory_resource` |
| `heap_.needsCollection` | `Interpreter::collectRoots` | なし。オブジェクト | A: `heap_needs_collection` |
| `heap_.pop` | `Interpreter::executeContainer` | なし。オブジェクト | A: `heap_pop` |
| `heap_.push` | `Interpreter::executeContainer` | なし。オブジェクト | A: `heap_push` |
| `heap_.reaches` | `Interpreter::keepHeapRead` | なし。オブジェクト | A: `heap_reaches` |
| `heap_.read` | `Interpreter::executeContainer`, `Interpreter::executePattern` | なし。オブジェクト | A: `heap_read` |
| `heap_.readCell` | `Interpreter::readReceiver`, `Interpreter::executeHeapRef` | なし。オブジェクト | A: `heap_read_cell` |
| `heap_.size` | `Interpreter::executeContainer`, `Interpreter::executePattern` | なし。オブジェクト | A: `heap_size` |
| `heap_.snapshot` | `Interpreter::executeContainer` | なし。オブジェクト | A: `heap_snapshot` |
| `heap_.storeNested` | `Interpreter::storeReceiver`, `Interpreter::executeHeapRef` | なし。オブジェクト | A: `heap_store_nested` |
| `heap_.words` | `Interpreter::executeHeapRef` | なし。オブジェクト | A: `heap_words` |
| `heap_.write` | `Interpreter::executeContainer` | なし。オブジェクト | A: `heap_write` |
| `heap_.writeCell` | `Interpreter::executeHeapRef` | なし。オブジェクト | A: `heap_write_cell` |
| `kernel::HeapLayoutId::index` | `Interpreter::executeContainer` | なし。純粋値（ABI 3、4.2の関数表の操作ではない） | I: P3で共通の公開C++20 inlineを使う。動的kernel symbol不要 |
| `kernel::HeapResult<kernel::HeapTypeId>::operator bool` | `Interpreter::valueHeapType` | なし。純粋値（ABI 3、4.2の関数表の操作ではない） | I: P3で共通の公開C++20 inlineを使う。動的kernel symbol不要 |
| `kernel::HeapRoot::cell` | `Interpreter::rootReference` | なし。オブジェクト | A: `heap_root_cell` |
| `kernel::HeapRoot::container` | `Interpreter::rootContainer`, `Interpreter::keepHeapRead` | なし。オブジェクト | A: `heap_root_container` |
| `kernel::HeapStatus::operator bool` | `Interpreter::collectRoots`, `Interpreter::heapStatus` | なし。純粋値（ABI 3、4.2の関数表の操作ではない） | I: P3で共通の公開C++20 inlineを使う。動的kernel symbol不要 |
| `kernel::HeapTypeId::index` | `Interpreter::typedRef` | なし。純粋値（ABI 3、4.2の関数表の操作ではない） | I: P3で共通の公開C++20 inlineを使う。動的kernel symbol不要 |
| `kernel::PatternFormatResult::operator bool` | `Interpreter::executePattern` | なし。純粋値（ABI 3、4.2の関数表の操作ではない） | I: P3で共通の公開C++20 inlineを使う。動的kernel symbol不要 |
| `kernel::Rng::child` | `Interpreter::run`, `Interpreter::fork` | なし。システムタスク | A: `rng_child` |
| `kernel::Rng::draw` | `Interpreter::urandom` | なし。システムタスク | A: `rng_draw` |
| `kernel::SlotId::index` | `Interpreter::run`, `Interpreter::rootPendingValue` | なし。純粋値（ABI 3、4.2の関数表の操作ではない） | I: P3で共通の公開C++20 inlineを使う。動的kernel symbol不要 |
| `kernel::StackRange::ofThisThread` | `Interpreter::run` | なし。基盤（ABI 3/5/9、4.2の群ではない） | H: P3でもhost loader/driverかtier内計数。生成resumeからは呼ばない |
| `kernel::add4` | `Interpreter::execute` | なし。純粋値（ABI 3、4.2の関数表の操作ではない） | I: P3で共通の公開C++20 inlineを使う。動的kernel symbol不要 |
| `kernel::allX` | `Interpreter::defaultValue`, `Interpreter::execute`, `Interpreter::syscall` | なし。純粋値（ABI 3、4.2の関数表の操作ではない） | I: P3で共通の公開C++20 inlineを使う。動的kernel symbol不要 |
| `kernel::and4` | `Interpreter::execute` | なし。純粋値（ABI 3、4.2の関数表の操作ではない） | I: P3で共通の公開C++20 inlineを使う。動的kernel symbol不要 |
| `kernel::asSigned` | `integerToReal` | なし。純粋値（ABI 3、4.2の関数表の操作ではない） | I: P3で共通の公開C++20 inlineを使う。動的kernel symbol不要 |
| `kernel::ashr4` | `Interpreter::execute` | なし。純粋値（ABI 3、4.2の関数表の操作ではない） | I: P3で共通の公開C++20 inlineを使う。動的kernel symbol不要 |
| `kernel::bits4` | `Interpreter::execute` | なし。純粋値（ABI 3、4.2の関数表の操作ではない） | I: P3で共通の公開C++20 inlineを使う。動的kernel symbol不要 |
| `kernel::caseMatch4` | `Interpreter::execute` | なし。純粋値（ABI 3、4.2の関数表の操作ではない） | I: P3で共通の公開C++20 inlineを使う。動的kernel symbol不要 |
| `kernel::ceq4` | `Interpreter::execute` | なし。純粋値（ABI 3、4.2の関数表の操作ではない） | I: P3で共通の公開C++20 inlineを使う。動的kernel symbol不要 |
| `kernel::cne4` | `Interpreter::execute` | なし。純粋値（ABI 3、4.2の関数表の操作ではない） | I: P3で共通の公開C++20 inlineを使う。動的kernel symbol不要 |
| `kernel::compileUdpRow` | `Interpreter::Interpreter` | なし。値の書き込み／純粋helper適合口（ABI 3） | A: `value_compile_udp_row` |
| `kernel::concat4` | `Interpreter::execute` | なし。純粋値（ABI 3、4.2の関数表の操作ではない） | I: P3で共通の公開C++20 inlineを使う。動的kernel symbol不要 |
| `kernel::countBits4` | `Interpreter::syscall` | なし。純粋値（ABI 3、4.2の関数表の操作ではない） | I: P3で共通の公開C++20 inlineを使う。動的kernel symbol不要 |
| `kernel::distChiSquare` | `Interpreter::syscall` | なし。システムタスク | A: `system_dist_chi_square` |
| `kernel::distErlang` | `Interpreter::syscall` | なし。システムタスク | A: `system_dist_erlang` |
| `kernel::distExponential` | `Interpreter::syscall` | なし。システムタスク | A: `system_dist_exponential` |
| `kernel::distNormal` | `Interpreter::syscall` | なし。システムタスク | A: `system_dist_normal` |
| `kernel::distPoisson` | `Interpreter::syscall` | なし。システムタスク | A: `system_dist_poisson` |
| `kernel::distT` | `Interpreter::syscall` | なし。システムタスク | A: `system_dist_t` |
| `kernel::distUniform` | `Interpreter::syscall` | なし。システムタスク | A: `system_dist_uniform` |
| `kernel::div4` | `Interpreter::execute` | なし。純粋値（ABI 3、4.2の関数表の操作ではない） | I: P3で共通の公開C++20 inlineを使う。動的kernel symbol不要 |
| `kernel::dumpOrder` | `Interpreter::memoryFile` | なし。システムタスク | A: `system_dump_order` |
| `kernel::eq4` | `Interpreter::execute` | なし。純粋値（ABI 3、4.2の関数表の操作ではない） | I: P3で共通の公開C++20 inlineを使う。動的kernel symbol不要 |
| `kernel::eventHandle` | `Interpreter::run` | なし。値の書き込み／純粋helper適合口（ABI 3） | A: `value_event_handle` |
| `kernel::formatInt` | `Interpreter::builtin`, `Interpreter::formatValue`, `Interpreter::memoryFile` | なし。システムタスク | A: `system_format_int` |
| `kernel::formatPattern` | `Interpreter::executePattern` | なし。システムタスク | A: `system_format_pattern` |
| `kernel::formatReal` | `Interpreter::builtin`, `Interpreter::formatValue` | なし。システムタスク | A: `system_format_real` |
| `kernel::formatString` | `Interpreter::formatValue` | なし。システムタスク | A: `system_format_string` |
| `kernel::formatStringCall` | `Interpreter::syscall` | なし。システムタスク | A: `system_format_string_call` |
| `kernel::formatTime` | `Interpreter::formatValue` | なし。システムタスク | A: `system_format_time` |
| `kernel::formatTimeReal` | `Interpreter::formatValue` | なし。システムタスク | A: `system_format_time_real` |
| `kernel::formattedString` | `Interpreter::formattedResult` | なし。システムタスク | A: `system_formatted_string` |
| `kernel::fullyInside` | `Interpreter::checkBounds` | なし。純粋値（ABI 3、4.2の関数表の操作ではない） | I: P3で共通の公開C++20 inlineを使う。動的kernel symbol不要 |
| `kernel::ge4` | `Interpreter::execute` | なし。純粋値（ABI 3、4.2の関数表の操作ではない） | I: P3で共通の公開C++20 inlineを使う。動的kernel symbol不要 |
| `kernel::gt4` | `Interpreter::execute` | なし。純粋値（ABI 3、4.2の関数表の操作ではない） | I: P3で共通の公開C++20 inlineを使う。動的kernel symbol不要 |
| `kernel::initialState` | `Interpreter::run` | なし。システムタスク | A: `system_initial_state` |
| `kernel::inside` | `Interpreter::storeBits`, `Interpreter::executeHeapRef`, `Interpreter::executeWide`, `Interpreter::refWide` | なし。純粋値（ABI 3、4.2の関数表の操作ではない） | I: P3で共通の公開C++20 inlineを使う。動的kernel symbol不要 |
| `kernel::land4` | `Interpreter::executeWide`, `Interpreter::execute` | なし。純粋値（ABI 3、4.2の関数表の操作ではない） | I: P3で共通の公開C++20 inlineを使う。動的kernel symbol不要 |
| `kernel::le4` | `Interpreter::execute` | なし。純粋値（ABI 3、4.2の関数表の操作ではない） | I: P3で共通の公開C++20 inlineを使う。動的kernel symbol不要 |
| `kernel::lnot4` | `Interpreter::executeWide`, `Interpreter::execute` | なし。純粋値（ABI 3、4.2の関数表の操作ではない） | I: P3で共通の公開C++20 inlineを使う。動的kernel symbol不要 |
| `kernel::loadMemory` | `Interpreter::memoryFile` | なし。システムタスク | A: `system_load_memory` |
| `kernel::lor4` | `Interpreter::executeWide`, `Interpreter::execute` | なし。純粋値（ABI 3、4.2の関数表の操作ではない） | I: P3で共通の公開C++20 inlineを使う。動的kernel symbol不要 |
| `kernel::lt4` | `Interpreter::execute` | なし。純粋値（ABI 3、4.2の関数表の操作ではない） | I: P3で共通の公開C++20 inlineを使う。動的kernel symbol不要 |
| `kernel::mask` | `Interpreter::run`, `Interpreter::storeBits`, `Interpreter::prepareHeap`, `Interpreter::resolve`, `Interpreter::scanned`, `Interpreter::scannedWord`, `Interpreter::builtin` | なし。純粋値（ABI 3、4.2の関数表の操作ではない） | I: P3で共通の公開C++20 inlineを使う。動的kernel symbol不要 |
| `kernel::mod4` | `Interpreter::execute` | なし。純粋値（ABI 3、4.2の関数表の操作ではない） | I: P3で共通の公開C++20 inlineを使う。動的kernel symbol不要 |
| `kernel::mul4` | `Interpreter::execute` | なし。純粋値（ABI 3、4.2の関数表の操作ではない） | I: P3で共通の公開C++20 inlineを使う。動的kernel symbol不要 |
| `kernel::ne4` | `Interpreter::execute` | なし。純粋値（ABI 3、4.2の関数表の操作ではない） | I: P3で共通の公開C++20 inlineを使う。動的kernel symbol不要 |
| `kernel::neg4` | `Interpreter::execute` | なし。純粋値（ABI 3、4.2の関数表の操作ではない） | I: P3で共通の公開C++20 inlineを使う。動的kernel symbol不要 |
| `kernel::negate1` | `Interpreter::executeWide` | なし。純粋値（ABI 3、4.2の関数表の操作ではない） | I: P3で共通の公開C++20 inlineを使う。動的kernel symbol不要 |
| `kernel::not4` | `Interpreter::execute` | なし。純粋値（ABI 3、4.2の関数表の操作ではない） | I: P3で共通の公開C++20 inlineを使う。動的kernel symbol不要 |
| `kernel::or4` | `Interpreter::execute` | なし。純粋値（ABI 3、4.2の関数表の操作ではない） | I: P3で共通の公開C++20 inlineを使う。動的kernel symbol不要 |
| `kernel::parseFormat` | `Interpreter::decode` | なし。システムタスク | A: `system_parse_format` |
| `kernel::plusargValue` | `Interpreter::syscall` | なし。システムタスク | A: `system_plusarg_value` |
| `kernel::position4` | `Interpreter::indexOf` | なし。純粋値（ABI 3、4.2の関数表の操作ではない） | I: P3で共通の公開C++20 inlineを使う。動的kernel symbol不要 |
| `kernel::pow4` | `Interpreter::execute` | なし。純粋値（ABI 3、4.2の関数表の操作ではない） | I: P3で共通の公開C++20 inlineを使う。動的kernel symbol不要 |
| `kernel::preparePlusargFormat` | `Interpreter::syscall` | なし。システムタスク | A: `system_prepare_plusarg_format` |
| `kernel::prepareScanFormat` | `Interpreter::scanPlan` | なし。システムタスク | A: `system_prepare_scan_format` |
| `kernel::randomInt` | `Interpreter::syscall` | なし。システムタスク | A: `system_random_int` |
| `kernel::readField` | `Interpreter::readSlot`, `Interpreter::readSlotWide` | なし。純粋値（ABI 3、4.2の関数表の操作ではない） | I: P3で共通の公開C++20 inlineを使う。動的kernel symbol不要 |
| `kernel::readFile` | `Interpreter::memoryFile` | なし。システムタスク | A: `system_read_file` |
| `kernel::redAnd4` | `Interpreter::execute` | なし。純粋値（ABI 3、4.2の関数表の操作ではない） | I: P3で共通の公開C++20 inlineを使う。動的kernel symbol不要 |
| `kernel::redNand4` | `Interpreter::execute` | なし。純粋値（ABI 3、4.2の関数表の操作ではない） | I: P3で共通の公開C++20 inlineを使う。動的kernel symbol不要 |
| `kernel::redNor4` | `Interpreter::execute` | なし。純粋値（ABI 3、4.2の関数表の操作ではない） | I: P3で共通の公開C++20 inlineを使う。動的kernel symbol不要 |
| `kernel::redOr4` | `Interpreter::execute` | なし。純粋値（ABI 3、4.2の関数表の操作ではない） | I: P3で共通の公開C++20 inlineを使う。動的kernel symbol不要 |
| `kernel::redXnor4` | `Interpreter::execute` | なし。純粋値（ABI 3、4.2の関数表の操作ではない） | I: P3で共通の公開C++20 inlineを使う。動的kernel symbol不要 |
| `kernel::redXor4` | `Interpreter::execute` | なし。純粋値（ABI 3、4.2の関数表の操作ではない） | I: P3で共通の公開C++20 inlineを使う。動的kernel symbol不要 |
| `kernel::repl4` | `Interpreter::execute` | なし。純粋値（ABI 3、4.2の関数表の操作ではない） | I: P3で共通の公開C++20 inlineを使う。動的kernel symbol不要 |
| `kernel::resolve4` | `Interpreter::resolve` | なし。値の書き込み／純粋helper適合口（ABI 3） | A: `value_resolve4` |
| `kernel::scanString` | `Interpreter::syscall` | なし。システムタスク | A: `system_scan_string` |
| `kernel::select4` | `Interpreter::execute` | なし。純粋値（ABI 3、4.2の関数表の操作ではない） | I: P3で共通の公開C++20 inlineを使う。動的kernel symbol不要 |
| `kernel::sext4` | `Interpreter::execute` | なし。純粋値（ABI 3、4.2の関数表の操作ではない） | I: P3で共通の公開C++20 inlineを使う。動的kernel symbol不要 |
| `kernel::shl4` | `Interpreter::execute` | なし。純粋値（ABI 3、4.2の関数表の操作ではない） | I: P3で共通の公開C++20 inlineを使う。動的kernel symbol不要 |
| `kernel::shr4` | `Interpreter::execute` | なし。純粋値（ABI 3、4.2の関数表の操作ではない） | I: P3で共通の公開C++20 inlineを使う。動的kernel symbol不要 |
| `kernel::sub4` | `Interpreter::execute` | なし。純粋値（ABI 3、4.2の関数表の操作ではない） | I: P3で共通の公開C++20 inlineを使う。動的kernel symbol不要 |
| `kernel::to2` | `Interpreter::executeWide`, `Interpreter::execute`, `Interpreter::scannedWord`, `Interpreter::syscall` | なし。純粋値（ABI 3、4.2の関数表の操作ではない） | I: P3で共通の公開C++20 inlineを使う。動的kernel symbol不要 |
| `kernel::trunc4` | `Interpreter::execute` | なし。純粋値（ABI 3、4.2の関数表の操作ではない） | I: P3で共通の公開C++20 inlineを使う。動的kernel symbol不要 |
| `kernel::truth4` | `truthOf`, `Interpreter::execute` | なし。純粋値（ABI 3、4.2の関数表の操作ではない） | I: P3で共通の公開C++20 inlineを使う。動的kernel symbol不要 |
| `kernel::udpOutput` | `Interpreter::execute` | なし。値の書き込み／純粋helper適合口（ABI 3） | A: `value_udp_output` |
| `kernel::udpOutputRead` | `Interpreter::execute` | なし。値の書き込み／純粋helper適合口（ABI 3） | A: `value_udp_output_read` |
| `kernel::udpStep` | `Interpreter::execute` | なし。値の書き込み／純粋helper適合口（ABI 3） | A: `value_udp_step` |
| `kernel::udpStepRead` | `Interpreter::execute` | なし。値の書き込み／純粋helper適合口（ABI 3） | A: `value_udp_step_read` |
| `kernel::urandomRange` | `Interpreter::urandom` | なし。システムタスク | A: `system_urandom_range` |
| `kernel::weq4` | `Interpreter::execute` | なし。純粋値（ABI 3、4.2の関数表の操作ではない） | I: P3で共通の公開C++20 inlineを使う。動的kernel symbol不要 |
| `kernel::wide::add` | `Interpreter::executeWide` | なし。値の書き込み／純粋helper適合口（ABI 3） | A: `value_wide_add` |
| `kernel::wide::allX` | `Interpreter::fillDefault`, `Interpreter::executeWide` | なし。値の書き込み／純粋helper適合口（ABI 3） | A: `value_wide_all_x` |
| `kernel::wide::ashr` | `Interpreter::executeWide` | なし。値の書き込み／純粋helper適合口（ABI 3） | A: `value_wide_ashr` |
| `kernel::wide::bitAnd` | `Interpreter::executeWide` | なし。値の書き込み／純粋helper適合口（ABI 3） | A: `value_wide_bit_and` |
| `kernel::wide::bitNot` | `Interpreter::executeWide` | なし。値の書き込み／純粋helper適合口（ABI 3） | A: `value_wide_bit_not` |
| `kernel::wide::bitOr` | `Interpreter::executeWide` | なし。値の書き込み／純粋helper適合口（ABI 3） | A: `value_wide_bit_or` |
| `kernel::wide::bitXnor` | `Interpreter::executeWide` | なし。値の書き込み／純粋helper適合口（ABI 3） | A: `value_wide_bit_xnor` |
| `kernel::wide::bitXor` | `Interpreter::executeWide` | なし。値の書き込み／純粋helper適合口（ABI 3） | A: `value_wide_bit_xor` |
| `kernel::wide::bits` | `Interpreter::executeHeapRef`, `Interpreter::executeWide`, `Interpreter::refWide`, `Interpreter::executePattern` | なし。値の書き込み／純粋helper適合口（ABI 3） | A: `value_wide_bits` |
| `kernel::wide::caseMatch` | `Interpreter::executeWide` | なし。値の書き込み／純粋helper適合口（ABI 3） | A: `value_wide_case_match` |
| `kernel::wide::ceq` | `Interpreter::executeWide` | なし。値の書き込み／純粋helper適合口（ABI 3） | A: `value_wide_ceq` |
| `kernel::wide::chunks` | `Interpreter::executeHeapRef`, `Interpreter::chunksAt`, `Interpreter::executeWide`, `Interpreter::refWide` | なし。値の書き込み／純粋helper適合口（ABI 3） | A: `value_wide_chunks` |
| `kernel::wide::cne` | `Interpreter::executeWide` | なし。値の書き込み／純粋helper適合口（ABI 3） | A: `value_wide_cne` |
| `kernel::wide::countBits` | `Interpreter::syscall` | なし。値の書き込み／純粋helper適合口（ABI 3） | A: `value_wide_count_bits` |
| `kernel::wide::div` | `Interpreter::executeWide` | なし。値の書き込み／純粋helper適合口（ABI 3） | A: `value_wide_div` |
| `kernel::wide::eq` | `Interpreter::executeWide` | なし。値の書き込み／純粋helper適合口（ABI 3） | A: `value_wide_eq` |
| `kernel::wide::fromReal` | `Interpreter::executeWide`, `Interpreter::execute`, `Interpreter::syscall` | なし。値の書き込み／純粋helper適合口（ABI 3） | A: `value_wide_from_real` |
| `kernel::wide::fromText` | `Interpreter::execute`, `Interpreter::scanned`, `Interpreter::scannedWord`, `Interpreter::formattedResult`, `Interpreter::syscall` | なし。値の書き込み／純粋helper適合口（ABI 3） | A: `value_wide_from_text` |
| `kernel::wide::ge` | `Interpreter::executeWide` | なし。値の書き込み／純粋helper適合口（ABI 3） | A: `value_wide_ge` |
| `kernel::wide::gt` | `Interpreter::executeWide` | なし。値の書き込み／純粋helper適合口（ABI 3） | A: `value_wide_gt` |
| `kernel::wide::hasUnknown` | `Interpreter::ticksOf`, `Interpreter::scanFormat`, `Interpreter::syscall` | なし。値の書き込み／純粋helper適合口（ABI 3） | A: `value_wide_has_unknown` |
| `kernel::wide::le` | `Interpreter::executeWide` | なし。値の書き込み／純粋helper適合口（ABI 3） | A: `value_wide_le` |
| `kernel::wide::lt` | `Interpreter::executeWide` | なし。値の書き込み／純粋helper適合口（ABI 3） | A: `value_wide_lt` |
| `kernel::wide::mod` | `Interpreter::executeWide` | なし。値の書き込み／純粋helper適合口（ABI 3） | A: `value_wide_mod` |
| `kernel::wide::mul` | `Interpreter::executeWide` | なし。値の書き込み／純粋helper適合口（ABI 3） | A: `value_wide_mul` |
| `kernel::wide::ne` | `Interpreter::executeWide` | なし。値の書き込み／純粋helper適合口（ABI 3） | A: `value_wide_ne` |
| `kernel::wide::neg` | `Interpreter::executeWide` | なし。値の書き込み／純粋helper適合口（ABI 3） | A: `value_wide_neg` |
| `kernel::wide::position` | `Interpreter::indexOf` | なし。値の書き込み／純粋helper適合口（ABI 3） | A: `value_wide_position` |
| `kernel::wide::pow` | `Interpreter::executeWide` | なし。値の書き込み／純粋helper適合口（ABI 3） | A: `value_wide_pow` |
| `kernel::wide::put` | `Interpreter::executeHeapRef`, `Interpreter::executeWide`, `Interpreter::refWide`, `Interpreter::syscall` | なし。値の書き込み／純粋helper適合口（ABI 3） | A: `value_wide_put` |
| `kernel::wide::redAnd` | `Interpreter::executeWide` | なし。値の書き込み／純粋helper適合口（ABI 3） | A: `value_wide_red_and` |
| `kernel::wide::redOr` | `Interpreter::executeWide` | なし。値の書き込み／純粋helper適合口（ABI 3） | A: `value_wide_red_or` |
| `kernel::wide::redXor` | `Interpreter::executeWide` | なし。値の書き込み／純粋helper適合口（ABI 3） | A: `value_wide_red_xor` |
| `kernel::wide::resize` | `Interpreter::chunksAt`, `Interpreter::executeWide` | なし。値の書き込み／純粋helper適合口（ABI 3） | A: `value_wide_resize` |
| `kernel::wide::select` | `Interpreter::executeWide` | なし。値の書き込み／純粋helper適合口（ABI 3） | A: `value_wide_select` |
| `kernel::wide::shl` | `Interpreter::executeWide` | なし。値の書き込み／純粋helper適合口（ABI 3） | A: `value_wide_shl` |
| `kernel::wide::sub` | `Interpreter::executeWide`, `Interpreter::scanned` | なし。値の書き込み／純粋helper適合口（ABI 3） | A: `value_wide_sub` |
| `kernel::wide::to2` | `Interpreter::setWide`, `Interpreter::executeWide`, `Interpreter::scanned`, `Interpreter::executePattern` | なし。値の書き込み／純粋helper適合口（ABI 3） | A: `value_wide_to2` |
| `kernel::wide::toReal` | `Interpreter::executeWide`, `Interpreter::realOf` | なし。値の書き込み／純粋helper適合口（ABI 3） | A: `value_wide_to_real` |
| `kernel::wide::toText` | `Interpreter::execute`, `Interpreter::scanFormat` | なし。値の書き込み／純粋helper適合口（ABI 3） | A: `value_wide_to_text` |
| `kernel::wide::truth` | `Interpreter::executeWide` | なし。値の書き込み／純粋helper適合口（ABI 3） | A: `value_wide_truth` |
| `kernel::wide::weq` | `Interpreter::executeWide` | なし。値の書き込み／純粋helper適合口（ABI 3） | A: `value_wide_weq` |
| `kernel::wide::wne` | `Interpreter::executeWide` | なし。値の書き込み／純粋helper適合口（ABI 3） | A: `value_wide_wne` |
| `kernel::wne4` | `Interpreter::execute` | なし。純粋値（ABI 3、4.2の関数表の操作ではない） | I: P3で共通の公開C++20 inlineを使う。動的kernel symbol不要 |
| `kernel::writeField` | `Interpreter::run` | なし。純粋値（ABI 3、4.2の関数表の操作ではない） | I: P3で共通の公開C++20 inlineを使う。動的kernel symbol不要 |
| `kernel::xnor4` | `Interpreter::execute` | なし。純粋値（ABI 3、4.2の関数表の操作ではない） | I: P3で共通の公開C++20 inlineを使う。動的kernel symbol不要 |
| `kernel::xor4` | `Interpreter::execute` | なし。純粋値（ABI 3、4.2の関数表の操作ではない） | I: P3で共通の公開C++20 inlineを使う。動的kernel symbol不要 |
| `output_.message` | `Interpreter::run`, `Interpreter::limitAt`, `Interpreter::designErrorIn`, `Interpreter::execute`, `Interpreter::warnOnce`, `Interpreter::syscall` | なし。システムタスク | A: `output_message` |
| `output_.write` | `Interpreter::stacktrace`, `Interpreter::syscall` | なし。システムタスク | A: `output_write` |
| `sched_.addChildProcess` | `Interpreter::fork` | なし。待ち・スケジューリング | A: `scheduler_add_child_process` |
| `sched_.addDelayedDriver` | `Interpreter::Interpreter` | なし。待ち・スケジューリング | A: `scheduler_add_delayed_driver` |
| `sched_.addEvent` | `Interpreter::run`, `Interpreter::waitJoin` | なし。待ち・スケジューリング | A: `scheduler_add_event` |
| `sched_.addFileMonitor` | `Interpreter::runBody` | なし。待ち・スケジューリング | A: `scheduler_add_file_monitor` |
| `sched_.addProcess` | `Interpreter::run`, `Interpreter::runBody` | あり: `add_process` | 現存 |
| `sched_.addProgram` | `Interpreter::run` | なし。待ち・スケジューリング | A: `scheduler_add_program` |
| `sched_.addProgramInitial` | `Interpreter::run` | なし。待ち・スケジューリング | A: `scheduler_add_program_initial` |
| `sched_.cancelWait` | `Interpreter::dropHeapWaits`, `Interpreter::dropIdle` | なし。待ち・スケジューリング | A: `scheduler_cancel_wait` |
| `sched_.deferCall` | `Interpreter::execute` | なし。報告 | A: `scheduler_defer_call` |
| `sched_.deferReport` | `Interpreter::execute` | なし。報告 | A: `scheduler_defer_report` |
| `sched_.detachDisplayMonitor` | `Interpreter::dropHeapWaits` | なし。待ち・スケジューリング | A: `scheduler_detach_display_monitor` |
| `sched_.driveDelayed` | `Interpreter::runBody` | なし。値の書き込み | A: `scheduler_drive_delayed` |
| `sched_.ended` | `Interpreter::run` | なし。待ち・スケジューリング | A: `scheduler_ended` |
| `sched_.ending` | `Interpreter::run`, `Interpreter::runBody`, `Interpreter::execute` | あり: `ending` | 現存 |
| `sched_.error` | `Interpreter::run` | なし。時刻・終了 | A: `scheduler_error` |
| `sched_.exitProgram` | `Interpreter::syscall` | なし。待ち・スケジューリング | A: `scheduler_exit_program` |
| `sched_.fail` | `Interpreter::fail`, `Interpreter::collectRoots` | あり: `fail` | 現存 |
| `sched_.failedHeapMonitorProcess` | `Interpreter::reportHeapMonitorLimit` | なし。待ち・スケジューリング | A: `scheduler_failed_heap_monitor_process` |
| `sched_.finished` | `Interpreter::collectRoots` | なし。時刻・終了 | A: `scheduler_finished` |
| `sched_.flushHeapChanges` | `Interpreter::execute` | なし。待ち・スケジューリング | A: `scheduler_flush_heap_changes` |
| `sched_.hasPending` | `Interpreter::tryRelease` | なし。待ち・スケジューリング | A: `scheduler_has_pending` |
| `sched_.heapMonitorLimited` | `Interpreter::reportHeapMonitorLimit` | なし。待ち・スケジューリング | A: `scheduler_heap_monitor_limited` |
| `sched_.hold` | `Interpreter::overrideStart` | なし。値の書き込み | A: `scheduler_hold` |
| `sched_.holdsAny` | `Interpreter::dropIdle` | なし。値の書き込み | A: `scheduler_holds_any` |
| `sched_.inPostponed` | `Interpreter::runBody` | なし。待ち・スケジューリング | A: `scheduler_in_postponed` |
| `sched_.kill` | `Interpreter::disableFork`, `Interpreter::killChildren` | なし。待ち・スケジューリング | A: `scheduler_kill` |
| `sched_.markHeld` | `Interpreter::run` | なし。値の書き込み | A: `scheduler_mark_held` |
| `sched_.printingTo` | `Interpreter::syscall` | なし。待ち・スケジューリング | A: `scheduler_printing_to` |
| `sched_.programStopped` | `Interpreter::runBody` | なし。時刻・終了 | A: `scheduler_program_stopped` |
| `sched_.reason` | `Interpreter::run` | なし。時刻・終了 | A: `scheduler_reason` |
| `sched_.release` | `Interpreter::runBody` | なし。値の書き込み | A: `scheduler_release` |
| `sched_.releaseProcess` | `Interpreter::tryRelease` | なし。待ち・スケジューリング | A: `scheduler_release_process` |
| `sched_.requestEnd` | `Interpreter::runBody`, `Interpreter::syscall` | あり: `request_end` | 現存 |
| `sched_.resourceLimit` | `Interpreter::limitAt`, `Interpreter::collectionLimit` | なし。時刻・終了 | A: `scheduler_resource_limit` |
| `sched_.run` | `Interpreter::run` | なし。基盤（ABI 3/5/9、4.2の群ではない） | H: P3でもhost loader/driverかtier内計数。生成resumeからは呼ばない |
| `sched_.runFinal` | `Interpreter::run` | なし。基盤（ABI 3/5/9、4.2の群ではない） | H: P3でもhost loader/driverかtier内計数。生成resumeからは呼ばない |
| `sched_.runtimeError` | `Interpreter::designErrorIn` | なし。時刻・終了 | A: `scheduler_runtime_error` |
| `sched_.scheduleNba` | `Interpreter::nbaSlot`, `Interpreter::nbaSlotWide` | あり: `schedule_nba` | 現存 |
| `sched_.setEndNote` | `Interpreter::runBody` | なし。時刻・終了 | A: `scheduler_set_end_note` |
| `sched_.setMonitor` | `Interpreter::runBody` | なし。待ち・スケジューリング | A: `scheduler_set_monitor` |
| `sched_.setMonitoring` | `Interpreter::syscall` | なし。待ち・スケジューリング | A: `scheduler_set_monitoring` |
| `sched_.setSafePointHook` | `Interpreter::run`, `Interpreter::prepareHeap` | なし。待ち・スケジューリング | A: `scheduler_set_safe_point_hook` |
| `sched_.start` | `Interpreter::run`, `Interpreter::fork`, `Interpreter::disable` | あり: `start` | 現存 |
| `sched_.strobe` | `Interpreter::runBody` | なし。待ち・スケジューリング | A: `scheduler_strobe` |
| `sched_.takeEndedFileMonitor` | `Interpreter::sweep` | なし。待ち・スケジューリング | A: `scheduler_take_ended_file_monitor` |
| `sched_.takeEndedProgramProcess` | `Interpreter::sweep` | なし。待ち・スケジューリング | A: `scheduler_take_ended_program_process` |
| `sched_.takeInterrupt` | `Interpreter::runBody` | なし。時刻・終了 | A: `scheduler_take_interrupt` |
| `sched_.takeOverflow` | `Interpreter::runBody` | なし。時刻・終了 | A: `scheduler_take_overflow` |
| `sched_.time` | `Interpreter::runtimeLine`, `Interpreter::execute`, `Interpreter::syscall` | あり: `time` | 現存 |
| `sched_.trigger` | `Interpreter::ended`, `Interpreter::runBody` | あり: `trigger` | 現存 |
| `sched_.triggerNbValue` | `Interpreter::runBody` | なし。待ち・スケジューリング | A: `scheduler_trigger_nb_value` |
| `sched_.triggeredValue` | `Interpreter::builtin` | なし。待ち・スケジューリング | A: `scheduler_triggered_value` |
| `sched_.visitPendingValues` | `Interpreter::collectRoots` | なし。待ち・スケジューリング | A: `scheduler_visit_pending_values` |
| `sched_.waitAny` | `Interpreter::runBody` | あり: `wait_mixed（namedなしならwait_any）` | A: `scheduler_wait_mixed_ex` heap付きdescriptorのため |
| `sched_.waitDelay` | `Interpreter::runBody` | あり: `wait_delay` | 現存 |
| `sched_.waitEvent` | `Interpreter::waitTriggers` | あり: `wait_event` | 現存 |
| `sched_.waitMonitor` | `Interpreter::waitCond` | あり: `wait_monitor（slotのみのdescriptor、部分対応の注記参照）` | A: `scheduler_wait_monitor_ex` heap依存のため |
| `sched_.waitNamed` | `Interpreter::waitJoin`, `Interpreter::runBody` | あり: `wait_named（flushPoint=trueのみ）` | A: `scheduler_wait_named_ex` 明示flush方針のため |
| `sched_.write` | `Interpreter::writeSlot`, `Interpreter::writeSlotWide` | あり: `write` | 現存 |
| `sched_.writeHeld` | `Interpreter::runBody` | なし。値の書き込み | A: `scheduler_write_held` |
| `stack_.nearlyUsedUp` | `Interpreter::tooDeep`, `Interpreter::runWaiter`, `Interpreter::callWith` | なし。基盤（ABI 3/5/9、4.2の群ではない） | H: P3でもhost loader/driverかtier内計数。生成resumeからは呼ばない |
| `store_.add` | `Interpreter::run` | なし。基盤（ABI 3/5/9、4.2の群ではない） | H: P3でもhost loader/driverかtier内計数。生成resumeからは呼ばない |
| `store_.element` | `Interpreter::run`, `Interpreter::readSlot`, `Interpreter::readSlotWide`, `Interpreter::collectRoots`, `Interpreter::keepHeapRead`, `Interpreter::readsOf` | あり: `slot_words` | 現存（検証済みread view、書き込みはwrite/NBA） |
| `store_.layout` | `Interpreter::run`, `Interpreter::readSlot`, `Interpreter::readSlotWide`, `Interpreter::writeSlotWide`, `Interpreter::slotWords`, `Interpreter::nbaSlotWide` | なし。基盤（ABI 3/5/9、4.2の群ではない） | H: P3でもhost loader/driverかtier内計数。生成resumeからは呼ばない |
| `store_.size` | `Interpreter::run` | なし。基盤（ABI 3/5/9、4.2の群ではない） | H: P3でもhost loader/driverかtier内計数。生成resumeからは呼ばない |
| `strings_.get` | `Interpreter::execute`, `Interpreter::scanFormat`, `Interpreter::builtin`, `Interpreter::executePattern`, `Interpreter::formatValue`, `Interpreter::memoryFile`, `Interpreter::syscall` | なし。システムタスク | A: `strings_get` |
| `strings_.intern` | `Interpreter::Interpreter`, `Interpreter::execute`, `Interpreter::scannedWord`, `Interpreter::builtin`, `Interpreter::formattedResult`, `Interpreter::stacktrace`, `Interpreter::syscall` | なし。システムタスク | A: `strings_intern` |
