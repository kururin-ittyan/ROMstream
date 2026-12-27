// ROMstream 最小スケッチ (Arduino 実コンパイル確認用、AVR 内蔵 EEPROM)
// ビルド例 (リポジトリルートから):
//   arduino-cli compile --fqbn arduino:avr:nano --library . examples/RomConfig
#include "ROMstream.h"
#include "ROMstreamAvrEeprom.h"

struct Config {
    uint16_t servo_center;
    int16_t trim;
    uint8_t mode;
    uint8_t reserved;
};

static romstream::AvrEepromBackend eeprom;
static romstream::FixedRecord<romstream::AvrEepromBackend, Config, 0>
    record(eeprom);

void setup() {
    Serial.begin(115200);

    Config config = {1500, 0, 0, 0};  // 初期値
    const romstream::LoadResult result = record.load(config);
    if (result == romstream::LoadResult::Ok) {
        Serial.println("loaded");
    } else {
        // Empty / VersionMismatch / Corrupt 等: 初期値で初期化する
        // (load は勝手に消さないので、初期化は呼び出し側の選択)
        Serial.println("initialize with defaults");
        record.clear();
        record.save(config);
    }
    Serial.print("servo_center=");
    Serial.println(config.servo_center);
    Serial.print("trim=");
    Serial.println(config.trim);
    Serial.print("mode=");
    Serial.println(config.mode);

    // 同内容の再 save は書き込み 0 回 (EEPROM 寿命保護)
    record << config;
    Serial.println(record.good() ? "good" : "fail");
}

void loop() {}
