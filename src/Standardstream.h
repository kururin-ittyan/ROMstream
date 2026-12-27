// Standardstream.h - ROMstream Ver.0.1.0 内包 (Stream シリーズ Phase 2 由来)
// Standardstream (アシスト層) の最小概念だけを置くヘッダ。
//
// 位置付け: Standardstream を別ライブラリ化する前に、最初の適用例
// ROMstream の中でアダプタ概念を実証するための置き場。
// ここに置くのは「意味論を持たない機械的手順」の共通語彙だけであり、
// ドメイン意味論 (設定フォーマット等) は ROMstream 側が持つ。
// 2つ目のドメインで同じ概念が必要になった時点で、独立ライブラリへの
// 昇格を検討する (docs/ARCHITECTURE.md §3 ルール5)。
//
// アダプタ概念「アドレス付きバイト対象」(AddressedByteTarget):
// 仮想関数基底クラスは作らない。以下のメソッド集合を持つ小さな型を
// テンプレートで受け取り、静的ディスパッチする。使わないアダプタは
// include しない (未使用 0 バイト)。
//
//   struct BackendConcept {
//       // 容量 (バイト)。コンパイル時定数であること。
//       // レコードが収まるかの static_assert に使う。
//       static const uint16_t capacity = ...;
//
//       // アドレス addr から 1 バイト読む。成功で true。
//       // 範囲外・対象エラーでは fail を立てて false。
//       bool read(uint16_t addr, uint8_t &out);
//
//       // アドレス addr へ 1 バイト書く。ただし現在値と同じなら
//       // 実際に書かない (update 相当。EEPROM 寿命保護の基本手段)。
//       // 書き込み完了まで待つかはアダプタ内部の選択だが、
//       // 制御ループを無期限に止めない上限を持つこと。
//       // 成功 (書いた / 同値で書かなかった) で true。
//       bool update(uint16_t addr, uint8_t value);
//
//       // 状態語彙: good / fail。失敗は sticky で、clear() まで保持する。
//       bool good() const;
//       bool fail() const;
//       void clear();  // 状態のみリセット (対象の中身は変えない)
//   };
//
// 概念に含めないもの: バルク転送最適化、ウェアレベリング、
// フォーマット解釈、キャッシュ/ミラーバッファ (Low RAM)。
#ifndef STANDARDSTREAM_H
#define STANDARDSTREAM_H

#include <stdint.h>  // AVR avr-gcc に C++ 標準ヘッダが無いため

#define STANDARDSTREAM_VERSION "0.1.0"

namespace standardstream {

// 状態ビット (std::ios の good/fail/eof と同じ語彙。RAMstream と共通)
enum StateBits {
    goodbit = 0,
    eofbit  = 1 << 0,
    failbit = 1 << 1
};

// アダプタ概念のうち、コンパイル時に検査できる部分だけを検査する traits。
// メソッド集合の有無は利用側の実体化時にコンパイラが検査する
// (C++11 で無理に SFINAE 検査を書くと可読性とコードサイズを損なうため)。
template <typename Backend>
struct AddressedByteTarget {
    static_assert(Backend::capacity > 0,
                  "Standardstream: Backend::capacity must be at least 1");
    static const uint16_t capacity = Backend::capacity;
};

} // namespace standardstream

#endif // STANDARDSTREAM_H
