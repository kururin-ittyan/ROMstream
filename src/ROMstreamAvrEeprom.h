// ROMstreamAvrEeprom.h - ROMstream 用 AVR 内蔵 EEPROM バックエンド
// opt-in ヘッダ。AVR 以外で include したらコンパイルエラーになる。
//
// EEPROM.h (Arduino 標準) ではなく avr-libc の <avr/eeprom.h> を直接
// 使う。理由: eeprom_update_byte が「同値なら書かない」をハードウェア
// 手順として持ち、余計なオブジェクトや仮想関数を持ち込まないため
// (Low RAM / Low Storage)。容量は E2END+1 のコンパイル時定数。
//
// 注意:
// - eeprom_update_byte は書き込み完了まで待つ (1バイト約3.3ms)。
//   変更バイト数が多い save はその分ブロックする。制御ループの
//   周期が厳しい場合は save のタイミングを利用者側で選ぶこと。
// - 割り込みとの競合対策は avr-libc 側の手順に委ねる。EEPROM を
//   割り込みハンドラとメインで共有する使い方は想定しない。
#ifndef ROMSTREAM_AVR_EEPROM_H
#define ROMSTREAM_AVR_EEPROM_H

#if !defined(__AVR__)
#error "ROMstreamAvrEeprom.h is for AVR targets only"
#endif

#include <avr/eeprom.h>
#include <avr/io.h>
#include <stdint.h>

#include "Standardstream.h"

namespace romstream {

// Standardstream アダプタ概念 (アドレス付きバイト対象) の AVR 実装。
// 状態は 1 バイトのみ保持する。
class AvrEepromBackend {
public:
    static const uint16_t capacity = static_cast<uint16_t>(E2END + 1);

    AvrEepromBackend() : state_(standardstream::goodbit) {}

    bool read(uint16_t addr, uint8_t &out) {
        if (addr >= capacity) {
            set_fail();
            return false;
        }
        out = eeprom_read_byte(reinterpret_cast<const uint8_t *>(addr));
        return true;
    }

    // 同値なら書かない (eeprom_update_byte の意味論そのまま)。
    bool update(uint16_t addr, uint8_t value) {
        if (addr >= capacity) {
            set_fail();
            return false;
        }
        eeprom_update_byte(reinterpret_cast<uint8_t *>(addr), value);
        return true;
    }

    bool good() const { return state_ == standardstream::goodbit; }
    bool fail() const { return (state_ & standardstream::failbit) != 0; }
    void clear() { state_ = standardstream::goodbit; }

private:
    void set_fail() {
        state_ = static_cast<uint8_t>(state_ | standardstream::failbit);
    }

    uint8_t state_;
};

} // namespace romstream

#endif // ROMSTREAM_AVR_EEPROM_H
