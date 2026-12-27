// ROMstream ホストテスト (Arduino 非依存)
// ビルド: g++ -std=c++11 -Wall -Wextra -Werror -I../src host_test.cpp -o host_test
#include "ROMstream.h"

#include <cstdio>
#include <cstring>

static int failures = 0;
static int checks = 0;

#define CHECK(cond)                                                     \
    do {                                                                \
        ++checks;                                                       \
        if (!(cond)) {                                                  \
            ++failures;                                                 \
            std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
        }                                                               \
    } while (0)

using romstream::FixedRecord;
using romstream::LoadResult;
using romstream::Record;
using romstream::SaveResult;

// モック EEPROM: 消去状態 0xFF、実書き込み回数カウンタ付き。
// update は同値なら書かず、カウンタも増やさない (AVR の
// eeprom_update_byte と同じ意味論)。
template <uint16_t Capacity>
struct MockEeprom {
    static const uint16_t capacity = Capacity;

    MockEeprom() : write_count(0), read_count(0),
                   fail_next_update(false), state_(0) {
        std::memset(data, 0xFF, Capacity);
    }

    bool read(uint16_t addr, uint8_t &out) {
        if (addr >= Capacity) {
            state_ = 1;
            return false;
        }
        ++read_count;
        out = data[addr];
        return true;
    }

    bool update(uint16_t addr, uint8_t value) {
        if (addr >= Capacity || fail_next_update) {
            fail_next_update = false;
            state_ = 1;
            return false;
        }
        if (data[addr] != value) {
            data[addr] = value;
            ++write_count;
        }
        return true;
    }

    bool good() const { return state_ == 0; }
    bool fail() const { return state_ != 0; }
    void clear() { state_ = 0; }

    // テスト専用: カウンタを経由しない直接操作 (破損の注入)
    void poke(uint16_t addr, uint8_t value) { data[addr] = value; }
    uint8_t peek_raw(uint16_t addr) const { return data[addr]; }

    uint8_t data[Capacity];
    int write_count;
    int read_count;
    bool fail_next_update;

private:
    uint8_t state_;
};

struct Config {
    uint16_t servo_center;
    int16_t trim;
    uint8_t mode;
    uint8_t reserved;
};

static bool config_equal(const Config &a, const Config &b) {
    return a.servo_center == b.servo_center && a.trim == b.trim &&
           a.mode == b.mode && a.reserved == b.reserved;
}

static void test_empty_then_roundtrip() {
    MockEeprom<1024> eeprom;
    FixedRecord<MockEeprom<1024>, Config, 0> record(eeprom);

    Config out = {1, 2, 3, 4};
    CHECK(record.load(out) == LoadResult::Empty);
    CHECK(out.servo_center == 1 && out.trim == 2);  // out は不変
    CHECK(record.fail());                           // sticky
    record.clear();
    CHECK(record.good());

    const Config saved = {1500, -12, 2, 0};
    CHECK(record.save(saved) == SaveResult::Ok);
    CHECK(record.good());
    // 初回 save は全バイト書く (消去状態 0xFF と偶然一致する
    // バイトは書かれないので、record_size 以下)
    CHECK(eeprom.write_count > 0);
    typedef FixedRecord<MockEeprom<1024>, Config, 0> RecordAt0;
    CHECK(eeprom.write_count <= RecordAt0::record_size);

    Config loaded = {0, 0, 0, 0};
    CHECK(record.load(loaded) == LoadResult::Ok);
    CHECK(config_equal(loaded, saved));
}

static void test_resave_same_writes_zero() {
    MockEeprom<1024> eeprom;
    FixedRecord<MockEeprom<1024>, Config, 0> record(eeprom);
    const Config saved = {1500, -12, 2, 0};
    CHECK(record.save(saved) == SaveResult::Ok);

    eeprom.write_count = 0;
    CHECK(record.save(saved) == SaveResult::Ok);
    CHECK(eeprom.write_count == 0);  // 同内容の再 save は書き込み 0 回
}

static void test_one_byte_change_minimal_writes() {
    MockEeprom<1024> eeprom;
    FixedRecord<MockEeprom<1024>, Config, 0> record(eeprom);
    Config saved = {1500, -12, 2, 0};
    CHECK(record.save(saved) == SaveResult::Ok);

    eeprom.write_count = 0;
    saved.mode = 3;  // ペイロード1バイトだけ変更
    CHECK(record.save(saved) == SaveResult::Ok);
    // 変更はペイロード1バイト + CRC 最大2バイト
    CHECK(eeprom.write_count >= 1);
    CHECK(eeprom.write_count <= 3);

    Config loaded = {0, 0, 0, 0};
    CHECK(record.load(loaded) == LoadResult::Ok);
    CHECK(config_equal(loaded, saved));
}

static void test_corruption_detection() {
    MockEeprom<1024> eeprom;
    FixedRecord<MockEeprom<1024>, Config, 0> record(eeprom);
    const Config saved = {1500, -12, 2, 0};
    CHECK(record.save(saved) == SaveResult::Ok);

    // ペイロード破損 → CRC 不一致で Corrupt、out は不変
    eeprom.poke(5, static_cast<uint8_t>(eeprom.peek_raw(5) ^ 0x01));
    Config out = {9, 9, 9, 9};
    CHECK(record.load(out) == LoadResult::Corrupt);
    CHECK(out.servo_center == 9);
    record.clear();
    eeprom.poke(5, static_cast<uint8_t>(eeprom.peek_raw(5) ^ 0x01));
    CHECK(record.load(out) == LoadResult::Ok);  // 戻せば読める

    // マジック破損 → Corrupt (Empty とは区別される)
    eeprom.poke(0, 0x00);
    CHECK(record.load(out) == LoadResult::Corrupt);
    record.clear();
    eeprom.poke(0, 'R');
    CHECK(record.load(out) == LoadResult::Ok);

    // 長さ破損 → Corrupt
    eeprom.poke(3, static_cast<uint8_t>(sizeof(Config) + 1));
    CHECK(record.load(out) == LoadResult::Corrupt);
    record.clear();
}

static void test_version_mismatch() {
    MockEeprom<1024> eeprom;
    FixedRecord<MockEeprom<1024>, Config, 0, 2> record_v2(eeprom);
    const Config saved = {1500, -12, 2, 0};
    CHECK(record_v2.save(saved) == SaveResult::Ok);

    FixedRecord<MockEeprom<1024>, Config, 0, 1> record_v1(eeprom);
    Config out = {9, 9, 9, 9};
    CHECK(record_v1.load(out) == LoadResult::VersionMismatch);
    CHECK(out.servo_center == 9);  // out は不変、勝手に消さない
    // データは残っているので v2 ではまだ読める
    CHECK(record_v2.load(out) == LoadResult::Ok);
    CHECK(config_equal(out, saved));

    // 呼び出し側が初期化を選ぶ: v1 で save し直せば v1 で読める
    record_v1.clear();
    const Config defaults = {1500, 0, 0, 0};
    CHECK(record_v1.save(defaults) == SaveResult::Ok);
    CHECK(record_v1.load(out) == LoadResult::Ok);
    CHECK(config_equal(out, defaults));
}

static void test_multiple_records_isolated() {
    MockEeprom<1024> eeprom;
    FixedRecord<MockEeprom<1024>, Config, 0> first(eeprom);
    FixedRecord<MockEeprom<1024>, Config, 64> second(eeprom);
    const Config a = {1000, 1, 1, 0};
    const Config b = {2000, 2, 2, 0};
    CHECK(first.save(a) == SaveResult::Ok);
    CHECK(second.save(b) == SaveResult::Ok);

    Config out_a = {0, 0, 0, 0};
    Config out_b = {0, 0, 0, 0};
    CHECK(first.load(out_a) == LoadResult::Ok);
    CHECK(second.load(out_b) == LoadResult::Ok);
    CHECK(config_equal(out_a, a));
    CHECK(config_equal(out_b, b));

    // 片方を erase してももう片方は無事
    CHECK(first.erase() == SaveResult::Ok);
    CHECK(first.load(out_a) == LoadResult::Empty);
    first.clear();
    CHECK(second.load(out_b) == LoadResult::Ok);
    CHECK(config_equal(out_b, b));
}

static void test_out_of_range_runtime_address() {
    MockEeprom<64> eeprom;
    // 容量 64 に record_size (5+6+2=13) が収まらないアドレス
    Record<MockEeprom<64>, Config> record(eeprom, 60);
    CHECK(!record.fits());
    const Config saved = {1500, -12, 2, 0};
    CHECK(record.save(saved) == SaveResult::OutOfRange);
    CHECK(eeprom.write_count == 0);  // 一切書いていない
    Config out = {9, 9, 9, 9};
    CHECK(record.load(out) == LoadResult::OutOfRange);
    CHECK(out.servo_center == 9);

    // 容量ちょうどに収まるアドレスは OK
    Record<MockEeprom<64>, Config> edge(
        eeprom, static_cast<uint16_t>(64 - record.record_size));
    CHECK(edge.fits());
    CHECK(edge.save(saved) == SaveResult::Ok);
    CHECK(edge.load(out) == LoadResult::Ok);
    CHECK(config_equal(out, saved));
}

static void test_backend_error() {
    MockEeprom<1024> eeprom;
    FixedRecord<MockEeprom<1024>, Config, 0> record(eeprom);
    const Config saved = {1500, -12, 2, 0};
    eeprom.fail_next_update = true;
    CHECK(record.save(saved) == SaveResult::BackendError);
    CHECK(record.fail());
    CHECK(eeprom.fail());
}

static void test_stream_operators() {
    MockEeprom<1024> eeprom;
    FixedRecord<MockEeprom<1024>, Config, 0> record(eeprom);
    const Config saved = {1500, -12, 2, 0};

    Config out = {0, 0, 0, 0};
    record >> out;  // 未初期化 → fail が立つ
    CHECK(record.fail());
    CHECK(record.last_load_result() == LoadResult::Empty);

    record << saved;  // sticky: fail 中は何もしない
    CHECK(eeprom.write_count == 0);

    record.clear();
    record << saved;
    CHECK(record.good());
    record >> out;
    CHECK(record.good());
    CHECK(record.last_load_result() == LoadResult::Ok);
    CHECK(config_equal(out, saved));
}

static void test_record_size() {
    // ヘッダ5 + ペイロード + CRC2
    typedef FixedRecord<MockEeprom<1024>, Config, 0> RecordAt0;
    CHECK(RecordAt0::record_size == 5 + sizeof(Config) + 2);
}

static void test_version() {
    CHECK(std::strcmp(ROMSTREAM_VERSION, "0.1.0") == 0);
    CHECK(std::strcmp(STANDARDSTREAM_VERSION, "0.1.0") == 0);
}

int main() {
    test_version();
    test_empty_then_roundtrip();
    test_resave_same_writes_zero();
    test_one_byte_change_minimal_writes();
    test_corruption_detection();
    test_version_mismatch();
    test_multiple_records_isolated();
    test_out_of_range_runtime_address();
    test_backend_error();
    test_stream_operators();
    test_record_size();

    std::printf("%d checks, %d failures\n", checks, failures);
    return failures == 0 ? 0 : 1;
}
