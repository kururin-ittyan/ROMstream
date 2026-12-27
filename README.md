# ROMstream

> **実機未検証**: Ver.0.1.0 は開発中の版です。ホストテスト（モック EEPROM）と Arduino Nano 向け実コンパイルまでは確認済みですが、実機での EEPROM 読み書き確認は未実施です（下記「検証状況」）。

EEPROM 等の不揮発性メモリへ設定レコードを保存・復元する、C++11 ヘッダオンリーのライブラリ。コアは Arduino 非依存。Stream シリーズの一つで、統括リポジトリの Phase 2 最小プロトタイプを個別ライブラリとして切り出したもの。

**Standardstream は独立ライブラリ化せず、ROMstream に内包する。** アドレス付き読み書きの機械的手順を表す Standardstream アダプタ概念は [`src/Standardstream.h`](src/Standardstream.h) として本ライブラリ内に置き、設定保存の意味論（フォーマット・初期化方針）は ROMstream が持つ。2つ目のドメインで同じ概念が必要になった時点で、Standardstream の独立化を改めて検討する。

- バージョン: **0.1.0**（`ROMSTREAM_VERSION`、内包する Standardstream も `STANDARDSTREAM_VERSION "0.1.0"`）
- 英語版: [README.en.md](README.en.md)
- 変更履歴: [CHANGELOG.md](CHANGELOG.md)
- ライセンス: [LICENSE](LICENSE)（Low Copyright Custom License v2.4）

## 設計判断

- **バージョン違いは移行を試みない。** `load()` が `VersionMismatch` を返す。ただし load は勝手に消去しないので、初期化（初期値で `save()`）するか、旧データを残すかは呼び出し側が選ぶ。
- **ウェアレベリングはしない。** 寿命保護は update 相当（同値バイトは書かない）のみ。同内容の再 `save()` は書き込み 0 回、1バイト変更なら変更分＋CRC の最大3バイトだけ書く。
- **原子性は保証しない。** 書き込み途中で電源が落ちると、次回 `load()` は CRC 不一致で `Corrupt` を返す。保証するのは「壊れた値を黙って使わない」ことまで。二重化（A/B スロット）は将来拡張。
- **ミラーバッファを持たない。** `load()` は CRC 検証とコピーの2回読みで、ペイロード大の RAM を追加で使わない。失敗時は出力引数を変更しない。
- **アドレス・バージョン・容量はコンパイル時定数。** `FixedRecord` はレコードがバックエンド容量に収まらなければ `static_assert` でコンパイル時に拒否する。実行時アドレス版 `Record` は `OutOfRange` を返す。
- **ペイロードは trivially copyable 前提**（`static_assert` で検査）。パディングとバイトオーダーは利用者責任で、同じボード／同じビルドでの保存・復元を前提とする。
- **状態は sticky**（RAMstream と同じ意味論）。`load()` が `Ok` 以外を返すと `fail` が立ち、`<<` / `>>` は `clear()` まで何もしない。初回起動の `Empty` も fail になるので、初期化フローでは `clear()` を挟む（下記 API 例）。
- **AVR の avr-gcc には C++ 標準ヘッダが無い**ため、C ヘッダ（`<stdint.h>` 等）と GCC 組み込み型特性（`__is_trivially_copyable`）を使う。

## レコードフォーマット

```
offset  size  内容
0       2     マジック 'R','S' (0x52, 0x53)
2       1     フォーマットバージョン (テンプレート引数 Version)
3       2     ペイロード長 (リトルエンディアン、sizeof(Payload))
5       N     ペイロード (Payload のバイト列)
5+N     2     CRC-16 (リトルエンディアン、対象はマジック〜ペイロード)
```

CRC は CRC-16/CCITT-FALSE（多項式 0x1021、初期値 0xFFFF、入出力反転なし、最終 XOR なし）のテーブルなし実装。

`load()` の判定順は 範囲 → マジック（消去状態 `0xFF,0xFF` なら `Empty`、それ以外の不一致は `Corrupt`）→ バージョン（`VersionMismatch`）→ 長さ（`Corrupt`）→ CRC（`Corrupt`）。バージョンを長さ／CRC より先に見るのは、構造体変更で長さも変わった旧データを `VersionMismatch` と報告するため。その代わりバージョン byte 自体の破損も `VersionMismatch` に見えるが、初期化方針はどちらも同じ。

## API

```cpp
#include "ROMstream.h"
#include "ROMstreamAvrEeprom.h"   // AVR 内蔵 EEPROM バックエンド (opt-in)

struct Config {
    uint16_t servo_center;
    int16_t  trim;
    uint8_t  mode;
    uint8_t  reserved;
};

romstream::AvrEepromBackend eeprom;
romstream::FixedRecord<romstream::AvrEepromBackend, Config, 0> record(eeprom);

Config config = {1500, 0, 0, 0};   // 初期値
switch (record.load(config)) {
case romstream::LoadResult::Ok:
    break;                          // 保存値を読み込んだ
default:                            // Empty / VersionMismatch / Corrupt 等
    record.clear();                 // sticky な fail を解いてから
    record.save(config);            // 初期値で初期化 (呼び出し側の選択)
    break;
}

config.trim = 5;
record << config;                   // save (変更バイトだけ書く)
record >> config;                   // load (成否は good()/last_load_result())
record.erase();                     // 未初期化状態に戻す
```

`LoadResult`: `Ok` / `Empty`（未初期化）/ `VersionMismatch` / `Corrupt`（マジック・長さ・CRC 不一致）/ `OutOfRange` / `BackendError`。`save()` / `erase()` は `SaveResult`（`Ok` / `OutOfRange` / `BackendError`）を返す。

バックエンド概念（内包する Standardstream アダプタ）は [`src/Standardstream.h`](src/Standardstream.h) に文書化。`capacity`（コンパイル時定数）、`read(addr, out)`、`update(addr, value)`（同値なら書かない）、`good()` / `fail()` / `clear()` を持つ小さな型をテンプレートで受け取る。仮想関数は使わない。自前のバックエンド型を用意すれば、AVR 以外の対象にもコアは使える。

例: [`examples/RomConfig/`](examples/RomConfig/)

## バックエンドの今後

| 対象 | 状態 |
| :--- | :--- |
| AVR 内蔵 EEPROM | **実装済み**（[`src/ROMstreamAvrEeprom.h`](src/ROMstreamAvrEeprom.h)、`avr/eeprom.h` の `eeprom_read_byte` / `eeprom_update_byte`、容量 `E2END+1`）。実機未検証 |
| ESP32（Preferences / NVS） | 未実装。キー値ストアとアドレス概念の写像（1スロット=1キー等）が設計判断 |
| RP2040 / RP2350（Flash エミュレーション） | 未実装。commit タイミングとセクタ消去の隠蔽が必要 |
| Nano R4（データフラッシュ） | 未実装。書き込み粒度・消去単位の確認から |
| 外付け I2C EEPROM | 未実装。Wirestream 経由でページ境界分割と書き込みサイクル待機（ACK ポーリング）を担うアダプタになる想定 |

## やらないこと（正直に）

- ウェアレベリング、暗号化、圧縮はしない。
- 原子性（二重化）は保証しない（上記）。書き込み途中の電源断は `Corrupt` として検出される。
- AVR バックエンドの `update` は1バイト約3.3ms ブロックする。変更バイトが多い `save()` はその分制御ループを止めるので、保存タイミングは利用者側で選ぶこと。
- ボードをまたぐフォーマット互換（パディング・バイトオーダー差）は保証しない。
- 実機確認は未実施（下記検証状況）。

## 対応アーキテクチャ

`library.properties` の `architectures=avr`。実装済みバックエンドが AVR 内蔵 EEPROM のみで、実コンパイル確認も Arduino Nano（AVR）のみのため。コア（`ROMstream.h` / `Standardstream.h`）自体は Arduino 非依存で、自前バックエンドを用意すれば他アーキテクチャでも使える想定だが、未確認のため対応とは謳わない。

## 検証状況（3層で分けて記録）

| 層 | 内容 | 結果 |
| :--- | :--- | :--- |
| ① ホスト | [`tests/host_test.cpp`](tests/host_test.cpp)（書き込み回数カウンタ付きモック EEPROM で、初回 Empty、往復、同内容再 save で書き込み0回、1バイト変更で最大3バイト、CRC／マジック／長さ破損、バージョン違い、複数レコード分離、容量ちょうど／範囲外、バックエンドエラー、ストリーム演算子の sticky、バージョン定数） | **全通過**（66 checks、`g++ -std=c++11 -Wall -Wextra -Werror`） |
| ① ホスト | ASan + UBSan 版（`ROMSTREAM_SANITIZE=1 bash tests/run_host_tests.sh`） | **全通過**（66 checks） |
| ① ホスト | 容量超過 `FixedRecord` と非 trivially copyable ペイロードのコンパイル失敗確認（[`tests/compile_fail/`](tests/compile_fail/)） | **確認済み**（`static_assert` で拒否） |
| ② 実コンパイル | Arduino Nano（`arduino:avr:nano`、AVR コア 1.8.8）向け [`examples/RomConfig/`](examples/RomConfig/) | **成功**（Flash 2,834 B / 30,720 B、RAM 263 B / 2,048 B。Serial 出力込みのスケッチ全体） |
| ③ 実機 | — | **未実施** |

## 開発内部資料について

