// ROMstream.h - Ver.0.1.0 (Stream シリーズ、Phase 2 プロトタイプから taskwith 化)
// EEPROM 等の不揮発性メモリへ設定レコードを保存・復元する
// C++11 ヘッダオンリー。コアは Arduino 非依存。
// 6原則: Low RAM / Low CPU / High Speed / High Quality / Low Storage /
//        Very Useful
//
// 位置付け: ドメイン層。設定保存の意味論 (フォーマット・初期化方針) は
// ここが持ち、アドレス付き読み書きの機械的手順は Standardstream の
// アダプタ概念 (Standardstream.h 参照) を満たすバックエンド型に委ねる。
// Standardstream は独立ライブラリ化せず、本ライブラリに内包する
// (src/Standardstream.h)。
//
// レコードフォーマット (アドレス Address から):
//   offset  size  内容
//   0       2     マジック 'R','S' (0x52, 0x53)
//   2       1     フォーマットバージョン (テンプレート引数 Version)
//   3       2     ペイロード長 (リトルエンディアン、sizeof(Payload))
//   5       N     ペイロード (Payload のバイト列)
//   5+N     2     CRC-16 (リトルエンディアン、対象はマジック〜ペイロード)
// CRC は CRC-16/CCITT-FALSE: 多項式 0x1021、初期値 0xFFFF、
// 入出力反転なし、最終 XOR なし。テーブルなしのビット単位実装
// (Low Storage。保存用途では速度は十分)。
//
// 方針 (Phase 2 で確定):
// - バージョン違いは移行を試みず VersionMismatch を返す。ただし load は
//   勝手に消去しない。初期化 (save で上書き) するかは呼び出し側が選ぶ。
// - ウェアレベリングはしない。寿命保護は update 相当
//   (同値バイトは書かない) のみ。同内容の再 save は書き込み 0 回。
// - 原子性は保証しない。書き込み途中の電源断では CRC 不一致として
//   検出され Corrupt が返る (壊れた値を黙って使わないことが保証)。
// - ミラーバッファを持たない。load は CRC 検証とコピーの2回読みで、
//   ペイロード大の RAM を追加で使わない。
#ifndef ROMSTREAM_H
#define ROMSTREAM_H

// AVR の avr-gcc には C++ 標準ヘッダ (<cstdint> / <type_traits> 等) が
// 無いため C ヘッダと GCC 組み込み型特性を使う (実コンパイルで確認)
#include <stddef.h>
#include <stdint.h>

#include "Standardstream.h"

#define ROMSTREAM_VERSION "0.1.0"

namespace romstream {

// load() の結果。初回起動 (Empty) と破損 (Corrupt) と
// バージョン違い (VersionMismatch) を区別できることが要点。
enum class LoadResult : uint8_t {
    Ok,               // 正常に読み込めた
    Empty,            // 未初期化 (マジック位置が消去状態 0xFF,0xFF)
    VersionMismatch,  // マジック一致だがバージョンが違う
    Corrupt,          // マジック/長さ/CRC のいずれかが不一致
    OutOfRange,       // レコードがバックエンド容量に収まらない
    BackendError      // バックエンドが fail (対象エラー)
};

// save() / erase() の結果。
enum class SaveResult : uint8_t {
    Ok,
    OutOfRange,
    BackendError
};

namespace detail {

inline uint16_t crc16_update(uint16_t crc, uint8_t byte) {
    crc = static_cast<uint16_t>(crc ^ (static_cast<uint16_t>(byte) << 8));
    for (int i = 0; i < 8; ++i) {
        crc = (crc & 0x8000)
                  ? static_cast<uint16_t>((crc << 1) ^ 0x1021)
                  : static_cast<uint16_t>(crc << 1);
    }
    return crc;
}

} // namespace detail

// 設定レコード1件。アドレスはコンストラクタ引数 (通常は定数を渡すので
// コンパイラが畳み込む)。コンパイル時に収まりを保証したい場合は
// 下の FixedRecord を使う。
//
// Payload は trivially copyable な構造体を想定する。パディングと
// バイトオーダーは利用者責任 (同じボード/同じビルドでの保存・復元を
// 前提とする。ボードをまたぐ互換は保証しない)。
template <typename Backend, typename Payload, uint8_t Version = 1>
class Record {
    static_assert(__is_trivially_copyable(Payload),
                  "ROMstream: Payload must be trivially copyable");
    static_assert(sizeof(Payload) <= 0xFFFF,
                  "ROMstream: Payload is too large");
    static_assert(Version != 0,
                  "ROMstream: Version must be at least 1");

    // Standardstream アダプタ概念のコンパイル時検査 (容量のみ)
    typedef standardstream::AddressedByteTarget<Backend> Target;

public:
    static const uint16_t header_size = 5;  // マジック2+バージョン1+長さ2
    static const uint16_t crc_size = 2;
    static const uint16_t record_size =
        static_cast<uint16_t>(header_size + sizeof(Payload) + crc_size);

    Record(Backend &backend, uint16_t address)
        : backend_(backend),
          address_(address),
          state_(standardstream::goodbit),
          last_load_(LoadResult::Empty) {}

    static uint8_t version() { return Version; }
    uint16_t address() const { return address_; }
    LoadResult last_load_result() const { return last_load_; }

    uint8_t state() const { return state_; }
    bool good() const { return state_ == standardstream::goodbit; }
    bool fail() const { return (state_ & standardstream::failbit) != 0; }
    explicit operator bool() const { return good(); }
    bool operator!() const { return !good(); }
    // clear(): 状態のみリセット。保存内容は変えない。
    void clear() { state_ = standardstream::goodbit; }

    // レコードがバックエンド容量に収まるか (実行時アドレス用)。
    bool fits() const {
        return address_ <= Target::capacity &&
               record_size <= static_cast<uint16_t>(Target::capacity -
                                                    address_);
    }

    // payload を保存する。変更バイトだけが実際に書かれる
    // (バックエンドの update 相当)。同内容の再 save は書き込み 0 回。
    SaveResult save(const Payload &payload) {
        if (!fits()) {
            set_fail();
            return SaveResult::OutOfRange;
        }
        const uint8_t *bytes =
            reinterpret_cast<const uint8_t *>(&payload);
        const uint16_t crc = record_crc(bytes);
        for (uint16_t i = 0; i < record_size; ++i) {
            const uint8_t value = record_byte(i, bytes, crc);
            if (!backend_.update(static_cast<uint16_t>(address_ + i),
                                 value)) {
                set_fail();
                return SaveResult::BackendError;
            }
        }
        return SaveResult::Ok;
    }

    // 保存内容を out へ読み込む。Ok 以外では out を変更しない。
    // 判定順: 範囲 → マジック (Empty/Corrupt) → バージョン →
    // 長さ → CRC。バージョンを長さ/CRC より先に見るのは、構造体変更で
    // 長さも変わった旧データを Corrupt ではなく VersionMismatch と
    // 報告するため (その代わりバージョン byte 自体の破損は
    // VersionMismatch に見える。初期化方針はどちらも同じ)。
    LoadResult load(Payload &out) {
        LoadResult result = load_impl(out);
        last_load_ = result;
        if (result != LoadResult::Ok) set_fail();
        return result;
    }

    // 未初期化状態に戻す (マジック2バイトを消去値 0xFF にする)。
    // ペイロード領域は残るが、次回 load は Empty を返す。
    SaveResult erase() {
        if (!fits()) {
            set_fail();
            return SaveResult::OutOfRange;
        }
        if (!backend_.update(address_, 0xFF) ||
            !backend_.update(static_cast<uint16_t>(address_ + 1), 0xFF)) {
            set_fail();
            return SaveResult::BackendError;
        }
        return SaveResult::Ok;
    }

    // ストリーム演算子。成否は good()/fail() と last_load_result() で
    // 確認する。状態が good でない間は何もしない (sticky、RAMstream と
    // 同じ意味論)。回復は clear() の明示呼び出しのみ。
    Record &operator<<(const Payload &payload) {
        if (good()) save(payload);
        return *this;
    }
    Record &operator>>(Payload &out) {
        if (good()) load(out);
        return *this;
    }

private:
    static const uint8_t kMagic0 = 0x52;  // 'R'
    static const uint8_t kMagic1 = 0x53;  // 'S'

    void set_fail() {
        state_ = static_cast<uint8_t>(state_ | standardstream::failbit);
    }

    // レコードの i バイト目 (save 時の生成用)
    static uint8_t record_byte(uint16_t i, const uint8_t *payload,
                               uint16_t crc) {
        if (i == 0) return kMagic0;
        if (i == 1) return kMagic1;
        if (i == 2) return Version;
        if (i == 3) return static_cast<uint8_t>(sizeof(Payload) & 0xFF);
        if (i == 4)
            return static_cast<uint8_t>((sizeof(Payload) >> 8) & 0xFF);
        if (i < header_size + sizeof(Payload))
            return payload[i - header_size];
        const uint16_t crc_index =
            static_cast<uint16_t>(i - header_size - sizeof(Payload));
        return (crc_index == 0) ? static_cast<uint8_t>(crc & 0xFF)
                                : static_cast<uint8_t>((crc >> 8) & 0xFF);
    }

    static uint16_t record_crc(const uint8_t *payload) {
        uint16_t crc = 0xFFFF;
        crc = detail::crc16_update(crc, kMagic0);
        crc = detail::crc16_update(crc, kMagic1);
        crc = detail::crc16_update(crc, Version);
        crc = detail::crc16_update(
            crc, static_cast<uint8_t>(sizeof(Payload) & 0xFF));
        crc = detail::crc16_update(
            crc, static_cast<uint8_t>((sizeof(Payload) >> 8) & 0xFF));
        for (size_t i = 0; i < sizeof(Payload); ++i)
            crc = detail::crc16_update(crc, payload[i]);
        return crc;
    }

    bool read_at(uint16_t offset, uint8_t &out) {
        return backend_.read(static_cast<uint16_t>(address_ + offset),
                             out);
    }

    LoadResult load_impl(Payload &out) {
        if (!fits()) return LoadResult::OutOfRange;

        uint8_t magic0 = 0, magic1 = 0;
        if (!read_at(0, magic0) || !read_at(1, magic1))
            return LoadResult::BackendError;
        if (magic0 == 0xFF && magic1 == 0xFF) return LoadResult::Empty;
        if (magic0 != kMagic0 || magic1 != kMagic1)
            return LoadResult::Corrupt;

        uint8_t stored_version = 0;
        if (!read_at(2, stored_version)) return LoadResult::BackendError;
        if (stored_version != Version) return LoadResult::VersionMismatch;

        uint8_t len_lo = 0, len_hi = 0;
        if (!read_at(3, len_lo) || !read_at(4, len_hi))
            return LoadResult::BackendError;
        const uint16_t stored_len =
            static_cast<uint16_t>(len_lo | (len_hi << 8));
        if (stored_len != sizeof(Payload)) return LoadResult::Corrupt;

        // 1回目: CRC 検証 (ペイロード大のバッファを持たない)
        uint16_t crc = 0xFFFF;
        for (uint16_t i = 0; i < header_size + sizeof(Payload); ++i) {
            uint8_t byte = 0;
            if (!read_at(i, byte)) return LoadResult::BackendError;
            crc = detail::crc16_update(crc, byte);
        }
        uint8_t crc_lo = 0, crc_hi = 0;
        if (!read_at(static_cast<uint16_t>(header_size + sizeof(Payload)),
                     crc_lo) ||
            !read_at(static_cast<uint16_t>(header_size + sizeof(Payload) +
                                           1),
                     crc_hi))
            return LoadResult::BackendError;
        const uint16_t stored_crc =
            static_cast<uint16_t>(crc_lo | (crc_hi << 8));
        if (stored_crc != crc) return LoadResult::Corrupt;

        // 2回目: 検証済みペイロードを out へコピー
        uint8_t *dst = reinterpret_cast<uint8_t *>(&out);
        for (size_t i = 0; i < sizeof(Payload); ++i) {
            if (!read_at(static_cast<uint16_t>(header_size + i), dst[i]))
                return LoadResult::BackendError;
        }
        return LoadResult::Ok;
    }

    Backend &backend_;
    uint16_t address_;
    uint8_t state_;
    LoadResult last_load_;
};

// アドレスがコンパイル時定数のレコード。容量に収まらない場合は
// static_assert でコンパイル時に拒否する (実行時 OutOfRange の前に
// 誤用を消す)。通常はこちらを使う。
template <typename Backend, typename Payload, uint16_t Address,
          uint8_t Version = 1>
class FixedRecord : public Record<Backend, Payload, Version> {
    typedef Record<Backend, Payload, Version> Base;
    static_assert(Address <= Backend::capacity &&
                      Base::record_size <=
                          static_cast<uint16_t>(Backend::capacity - Address),
                  "ROMstream: record does not fit in backend capacity");

public:
    explicit FixedRecord(Backend &backend) : Base(backend, Address) {}
    static uint16_t fixed_address() { return Address; }
};

} // namespace romstream

#endif // ROMSTREAM_H
