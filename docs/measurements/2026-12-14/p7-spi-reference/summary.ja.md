# SPI AVIP の比較条件の検証（2026-12-14）

[English](summary.md) · [実行条件と波形のハッシュ](results.json)

**他のシミュレータとの速度比較は保留です。** [マニフェスト](../../../../bench/uvm/spi_avip.json)にある転送試験 4 件で、kirimasim [ad1930a9](https://github.com/kurochan001/kirimasim/commit/ad1930a9d2a7a193f0e7bec2862143ec6f8a5699) と Xezim [22a8ad2f](https://github.com/aionhw/xezim/commit/22a8ad2f6ca8a3b83fd0f1bd8e95ef6363cade7b) はどちらも終了コード 0 で、終了時刻とスコアボードのメッセージが一致しました。UVM のエラーと致命的エラーも双方 0 件です。転送内容には差がありました。

| 転送幅（ビット） | 終了時刻（ns） | リセット・クロック・チップ選択 | MOSI と MISO |
| --- | ---: | --- | --- |
| 8 | 2,210 | 一致 | 不一致 |
| 16 | 3,810 | 一致 | 不一致 |
| 32 | 7,010 | 一致 | 不一致 |
| 64 | 13,410 | 一致 | 不一致 |

両データ線で確定値 1 が現れたのは kirimasim の波形だけでした。今回のビルドと設定での観測で、原因は未確認です。基本試験には転送がないため、転送内容の同等性を判定できません。別に実行した最大長の試験は終了時刻も異なりました。

同じリビジョンの SPI AVIP と UVM を変更せずに使い、`UVM_NO_DPI`、seed 0、時間単位 1 ns、時間精度 1 ps を指定しました。各 VCD の `SpiHdlTop.spiInterface` にある 1 ビット信号 6 本を調べました。信号ごとに同一時刻の最後の値を取り、直前と同じ値を取り除きました。`[時刻（ps）, 小文字の値]` のペアのリストを Python の `json.dumps` の既定設定で直列化し、UTF-8 のバイト列から SHA-256 を求めました。転送内容の差だけで [PERFORMANCE 2](../../../spec/PERFORMANCE.ja.md) の比較条件を満たしません。アサーションとカバレッジの設定が同等かは未確認です。
