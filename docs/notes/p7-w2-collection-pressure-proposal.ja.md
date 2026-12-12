# P7 W2：安全点での回収を、ヒープが増えたときだけにする — 提案

[English](p7-w2-collection-pressure-proposal.md) · この日本語版は英語版の訳です。英語版が正本で、食い違うときは英語版に従います。

日付：2026-12-12。基準 `8bfd7a47`。状態：**2026-12-12 に承認**。3 つの問いとも (a)。下の修正は RUNTIME_ABI・UNSPECIFIED_BEHAVIOR・CLI.md に入りました。[基準測定の文書](p7-uvm-baseline.ja.md)の項目 W2 で、2026-12-12 に 5 項目の 2 つ目として承認されました。この文書は、規則と、それを載せる RUNTIME_ABI・UNSPECIFIED_BEHAVIOR・CLI.md の修正と、試験を示します。

## 今どうなっているか

- **すべての安全点で回収している。** スケジューラは、外側の領域が空になった後と、タイムスロットの NBA 領域を片づけた後に、VM の安全点のフックを呼びます（RUNTIME_ABI 6、「Container implementation status」）。そこで `Interpreter::collectSafePoint` が `collectRoots` を呼び、次のことをします：
  - 型つきの根をすべて公開する。
  - イベントの登録簿を回収する。
  - 前回のトレースから根も 2 つの格納先も変わっていなければ飛ばし、そうでなければヒープと文字列をトレースする。
- **圧迫の判定はあるが、そこでは使われていない。** `Heap::underPressure`（前回の回収から割り当てた要素が、生き残った数の 2 倍に達し、かつ 1024 以上）と `Strings::underPressure`（生きている数かバイト数の 2 倍、最低 256 個か 64 KiB）を確かめるのは、一時値の修正（transient-value amendment）による命令の境界での経路 `collectAtInstruction` だけです。
- **費用。** 基準測定（F4）では、`spi_avip` のすべての安全点で回収があり、`SpiSimpleFd64BitsTest` で 9,982 回、シミュレーション 1.10 秒のうち 0.56 秒でした。転送 1 回で増える時間の 3 分の 2 から 5 分の 4 にあたります。

## 試したこと

`8d627413` の一時的なビルド（コミットしない）で、ヒープか文字列が圧迫されていなければ `collectRoots` の前にフックから戻るようにしました。イベントの登録簿は、すでにある物理的な拡張の前の回収に任せました。W1 のツールで、変更していない同じコードと 1 つの系列の中で交互に、各条件 5 回ずつ測りました。クラウドのホストで、論理 CPU 2 個でロードアベレージが 1.01 に達したため、系列は探索的のラベルつきです。[記録](../measurements/2026-12-12/p7-w2-pressure/summary.md)。記録の B のバージョンの行は、ビルドの作業ツリーを構成したときのコミットを示していますが、コードは `8d627413` に変更を加えたものです。

| ソースから | 今（秒） | 圧迫時のみ（秒） | 比 |
| --- | --- | --- | --- |
| `SpiBaseTest` | 2.41 | 2.30 | 0.955 |
| `SpiSimpleFd8BitsTest` | 2.52 | 2.27 | 0.900 |
| `SpiSimpleFd16BitsTest` | 2.58 | 2.27 | 0.882 |
| `SpiSimpleFd32BitsTest` | 2.72 | 2.28 | 0.838 |
| `SpiSimpleFd64BitsTest` | 2.92 | 2.27 | 0.778 |

- **速さ。** 転送 1 回あたりの時間は 22〜102 ms から、0 のばらつきの範囲（−3〜−7 ms）まで下がりました。転送ごとに増えていた時間は、回収だったということです。
- **出力とメモリ。** 両方のビルドのすべての実行がマニフェストのとおりに終わり、標準出力は試験ごとに同じでした。ピーク RSS の中央値は 489 MiB から 491 MiB へ、1.7 MiB 増えました。
- **単体テスト。** 同じ一時的な変更で、`kirimasim_unit_tests` の 1,185 件のうち 38 件が失敗しました（[一覧](../measurements/2026-12-12/p7-w2-pressure/unit-tests.json)）。`kirimasim_class_vm_execution_tests` の 22 件は通りました。失敗した試験は、安全点で公開する根が正しいこと、つまり、フレーム・保留中の NBA・参照・保持された活性化が値を持つ間はその値が生き残り、何も持たなくなったら次の安全点で回収されることを確かめるものです。スイート別では次のとおりです：

| スイート | 失敗した試験 |
| --- | --- |
| `VmContainer` | 10 |
| `VmEvent` | 9 |
| `VmEventGc` | 8 |
| `StructEvent` | 5 |
| `Activation` | 2 |
| `StructArrayMember`・`VmActivation`・`VmNbaEvent`・`VmNbaOrigin` | 各 1 |

  圧迫時だけの回収では、これらの小さな設計はしきい値に届かないので、試験が期待する回収が起きません。試験が確かめている内容が間違っているのではなく、確かめるには回収が起きる必要があります。

## 回収の時刻を観測できるもの

- **観測できないもの。** オブジェクトの識別子、`%p` が表示する番号、クラスキーの順序、イベントや chandle の番号は、オブジェクトがいつ回収されるかに左右されません：
  - `object.id` は Context 全体のカウンタで、再利用されません（[クラスの実行時](class-runtime-proposal.md)、8）。
  - `%p` はクラスごとのオブジェクトを生成順に数えます（SYSTEM_TASKS）。
  - クラスキーは生成順に並びます（UNSPECIFIED_BEHAVIOR J8）。
  - 再利用した表の要素は世代で確かめます（RUNTIME_ABI 6）。
- **カウンタはない。** `--stats=json` には回収の回数がなく（J1 は後回し）、PerfCount も回収を数えません。
- **`weak_reference`。** `get()` は、オブジェクトが回収されると null を返します（8.30、J6）。回収の時刻が見える言語の構文はこれだけです。ただし `front` はまだ `std::weak_reference` を SIR に落としていないので、今はソースの設計からは見えません。
- **メモリ。** 圧迫時だけの回収では、回収の前にヒープが生きている要素の 2 倍と最低値まで育つことがあります。マシンのメモリに近い設計は、より早く resource_limit（終了コード 6）で止まります。

## 規則

- **圧迫されたときに回収する。** スケジューラの安全点で、VM はヒープか文字列が圧迫されたときだけ回収します。圧迫の判定は、命令の境界の経路と同じものを使います。
- **決定的である。** 判定は時間ではなく要素数とバイト数で数えるので、同じ入力はどの実行、どのホストでも同じ点で回収します。
- **イベント。** イベントの登録簿はそれらと一緒に回収し、物理的な拡張の前の回収も今のまま残します。
- **仕様にはすでにある。** RUNTIME_ABI 6 はすでに「割り当ての圧迫としきい値は決定的で、前回の生存集合に比例する」こと、零時間ループの中の有界な生存集合が繰り返しとともに増えないことを求めています。この規則は、同じ判定を安全点にも当てはめるものです。
- **もう 1 つの動作。** `--collect=every-safe-point` は今の動作を残します。上の試験のためと、根の漏れを探す人のためのものです。

実装する 1 か所は `Interpreter::collectSafePoint` です。`collectAtInstruction` はすでに同じ判定を使っています。

## 修正

**RUNTIME_ABI 6、「Container implementation status」の後に段落を追加：**

> **Collection at safe points (P7 W2, approved <date>):** at the scheduler's safe points the VM collects the container heap, the strings and the event registry when the heap or the strings are under pressure (`Heap::underPressure`, `Strings::underPressure`). The thresholds are those of the transient-value amendment: deterministic, and twice the previous live set with a fixed minimum. The event registry also collects before physical growth, as before. Under `--collect=every-safe-point` (CLI.md 2.2) the VM collects at every safe point whose roots or stores changed, as it did before this amendment. A Context records the mode it was given, and the driver gives it the option's value.

（訳：スケジューラの安全点で、VM はヒープか文字列が圧迫されているとき（`Heap::underPressure`・`Strings::underPressure`）に、コンテナのヒープ、文字列、イベントの登録簿を回収する。しきい値は一時値の修正のもので、決定的であり、前回の生存集合の 2 倍に固定の最低値を加える。イベントの登録簿は、これまでどおり物理的な拡張の前にも回収する。`--collect=every-safe-point`（CLI.md 2.2）のときは、この修正の前と同じく、根か格納先が変わったすべての安全点で回収する。Context は与えられた動作を記録し、ドライバはオプションの値を与える。）

実装状況の文「The interpreter also compares the typed root set, so dropping the last reference triggers collection without another heap write」に「under `--collect=every-safe-point`」を加えます。

**UNSPECIFIED_BEHAVIOR 6.10 に行を追加：**

> | J10 | When collection happens: at a safe point once the heap or the strings have grown to twice what survived the last collection, with a fixed minimum; the same input collects at the same points. `weak_reference` (J6) and memory use are the only ways to see it | `--collect=every-safe-point` | 8.29, 8.30 | P7 | approved <date> |

（訳：回収がいつ起きるか。ヒープか文字列が、前回の回収で生き残った量の 2 倍と固定の最低値に育った後の安全点。同じ入力は同じ点で回収する。これを見る方法は `weak_reference`（J6）とメモリの使用量だけ。）

**CLI.md 2.2 に行を追加：**

> | `--collect=pressure\|every-safe-point` | When the VM collects the heap: when it has grown to twice what survived the last collection (`pressure`, the default), or at every safe point whose roots or stores changed (`every-safe-point`, slower; for tests and for finding a missing root). RUNTIME_ABI.md 6 (approved <date>) | P7 W2 |

（訳：VM がヒープを回収する時：前回の回収で生き残った量の 2 倍に育ったとき（`pressure`、既定）、または根か格納先が変わったすべての安全点（`every-safe-point`、遅い。試験と根の漏れ探しのため）。）

## 試験

- **38 件の試験。** Context に `every-safe-point` の動作を設定し、期待値はすべてそのまま残します。これは期待値ではなく準備の変更です。そう扱ってよいかを問い 2 で尋ねます。
- **上限の新しい試験。** 到達できないコンテナ、文字列、オブジェクトを、多くのタイムスロットにわたって、また零時間ループの中で割り当てる設計です。`pressure` では生きている要素が、生き残った数の 2 倍と最低値を下回り続け、両方の動作で出力が同じであることを確かめます。
- **決定性の新しい試験。** 同じ設計を 2 回動かし、回収した点の並びが同じであることを確かめます。数えるのは Context の試験用のフックで、オプションではありません。
- **試験スイート。** コミットの前に両方の動作で 1 度ずつ流し、出力が同じであることを確かめます。
- **W1 のツール。** 保守者のホストで `spi_avip` の前後を測ります。

## コミット

1. 修正。`Approved-by` つき。
2. Context とドライバの動作、`Interpreter::collectSafePoint` の規則、38 件の試験の準備、2 つの新しい試験。
3. 保守者のホストで、ツールによる `spi_avip` の前後。

新しい依存関係はありません。

## 保守者への問い

1. **きっかけ。**
   - (a) 圧迫。命令の境界の経路がすでに使っている判定で（おすすめ：両方の経路で 1 つの判定になり、決定的で生存集合に比例することはすでに求められている）。
   - (b) N 回の安全点ごと。
   - (c) すべての安全点のまま、根の公開を差分にする。トレースはすでに変わらない根を飛ばしており、残っているのは公開そのものです。差分にするのはより大きな変更です。
2. **38 件の試験。**
   - (a) CLI.md に載せる CLI のオプション `--collect=every-safe-point` を設け、試験はその Context の設定を使う（おすすめ：隠れたスイッチにならず、試験はすべての安全点を確かめ続け、オプションは根の漏れを探すストレスモードにもなる）。
   - (b) Context の設定だけにし、CLI のオプションは設けない。
   - (c) 期待値のプルリクエストで、期待値を変える。
3. **イベントの登録簿。**
   - (a) ヒープと文字列と一緒に回収し、物理的な拡張の前の回収も今のまま残す（おすすめ：試したとおり）。
   - (b) 今までどおり、すべての安全点で回収する。その費用だけを分けては測っていません。

**2026-12-12 の回答：** 3 つとも (a)。その後、「未確認」のうち 2 点を確かめました。ヒープの割り当てに失敗したときは、回収せずにその命令で resource_limit を報告します（`Interpreter::heapStatus`）。RUNTIME_ABI 6 には、どちらの動作でもそうなることを書きました。8.29 と 8.30 の本文は手元になかったので、J10 は J1 と J6 がすでに使っている節番号に合わせ、規格の言うことではなく kirimasim の規則として書きました。

## 実装（2026-12-12）

- **コード。** `Context::setCollection` が動作を持ち、ドライバが `--collect` から設定します。`Interpreter::collectSafePoint` は、`pressure` のときヒープか文字列が圧迫されていなければ `collectRoots` の前に戻ります。38 件の試験は `every-safe-point` を設定します。自分で Context を作る 32 件は作った直後に、`StructEvent` と `StructArrayMember` の 6 件はそれぞれのファイルの共通の補助関数の中で設定します。期待値はどれも変えていません。上限と決定性の新しい試験は `VmContainer.PressureCollectionBoundsTheHeapAndRepeatsItsPoints` で、タイムスロットをまたぐ場合と `#0` の待ちの場合を確かめます。
- **試験（クラウドのホスト、release プリセット）。**
  - `kirimasim_unit_tests` は 1,190 件すべて、`kirimasim_class_vm_execution_tests` は 22 件すべて通りました。
  - 試験スイートは、`pressure` で 16,589 件すべて通り、各実行にオプションを加えるラッパーを通した `every-safe-point` でも 16,589 件すべて通りました。
  - ctest のそれ以外の 2,210 件も通りました。
- **`spi_avip`。** 同じバイナリを 1 つの系列の中で、`every-safe-point`（A、同じラッパーを通す）と既定（B）で測りました。すべての実行がマニフェストのとおりに終わり、標準出力は試験ごとに同じでした。ロードアベレージが 1.07 に達したため、系列は探索的です。[記録](../measurements/2026-12-12/p7-w2-implemented/summary.md)。

| ソースから | `every-safe-point`（秒） | `pressure`（秒） | 比 |
| --- | --- | --- | --- |
| `SpiBaseTest` | 2.55 | 2.45 | 0.961 |
| `SpiSimpleFd8BitsTest` | 2.79 | 2.46 | 0.882 |
| `SpiSimpleFd64BitsTest` | 3.22 | 2.63 | 0.816 |

  転送 1 回あたりの時間は 47〜134 ms から 2〜35 ms に下がりました。数として使う前後は、保守者のホストで測ります。

## 未確認

- IEEE 1800-2023 の 8.29 と 8.30 が、オブジェクトが回収される時について何と言っているか。修正の節番号を確定する前に読みます。
- ヒープの割り当てに失敗したとき、resource_limit を報告する前に回収するか。しないなら、今はメモリに収まる実行が `pressure` では足りなくなることがあります。
- ネイティブ層：上のフックは VM のものです。生成コードが別の経路で回収するか、どのくらいの頻度かは、実装の中で読みます。
- 一時的な変更のもとでの、上の 2 つ以外の単体テストの実行ファイル（`kirimasim_class_front_tests` など）。実装後は、ctest のすべてが通っています（上記）。
- 保守者のホストでの同じ系列と、ヒープも文字列も使わない設計への影響。そうした設計はフックを入れないので、変わらないはずです。
