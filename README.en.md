# ROMstream

> **Not verified on real hardware**: Ver.0.1.0 is a development version. Host tests (mock EEPROM) and a real compile for Arduino Nano have passed, but EEPROM read/write on real hardware has not been verified yet (see "Verification status" below).

A C++11 header-only library that saves and restores configuration records on EEPROM-class non-volatile memory. The core is Arduino-independent. Part of the Stream series; split out as an individual library from the Phase 2 minimal prototype in the series planning repository.

**Standardstream is not a separate library; it is bundled inside ROMstream.** The Standardstream adapter concept — the mechanical procedure of addressed read/write — lives in [`src/Standardstream.h`](src/Standardstream.h) within this library, while ROMstream owns the configuration-storage semantics (format, initialization policy). If a second domain needs the same concept, making Standardstream independent will be reconsidered then.

- Version: **0.1.0** (`ROMSTREAM_VERSION`; the bundled Standardstream is also `STANDARDSTREAM_VERSION "0.1.0"`)
- Japanese version: [README.md](README.md)
- Changelog: [CHANGELOG.md](CHANGELOG.md)
- License: [LICENSE](LICENSE) (Low Copyright Custom License v2.4)

## Design decisions

- **Version differences are not migrated.** `load()` returns `VersionMismatch`. But load never erases on its own, so the caller chooses whether to initialize (save defaults) or keep the old data.
- **No wear leveling.** Lifetime protection is update semantics only (unchanged bytes are not written). Re-saving identical content writes 0 bytes; a 1-byte change writes at most 3 bytes (the change plus CRC).
- **No atomicity guarantee.** If power is lost mid-write, the next `load()` returns `Corrupt` on CRC mismatch. What is guaranteed is only "damaged values are never used silently". Dual slots (A/B) are a future extension.
- **No mirror buffer.** `load()` reads twice (CRC verification, then copy) and uses no extra payload-sized RAM. On failure the output argument is left unchanged.
- **Address, version and capacity are compile-time constants.** `FixedRecord` is rejected by `static_assert` if the record does not fit the backend capacity; the runtime-address `Record` returns `OutOfRange`.
- **Payload must be trivially copyable** (checked by `static_assert`). Padding and byte order are the user's responsibility; saving and restoring on the same board/build is assumed.
- **State is sticky** (same semantics as RAMstream). If `load()` returns anything but `Ok`, `fail` is set and `<<` / `>>` do nothing until `clear()`. The first-boot `Empty` also sets fail, so the initialization flow inserts `clear()` (see the API example).
- **AVR avr-gcc has no C++ standard headers**, so C headers (`<stdint.h>` etc.) and GCC built-in type traits (`__is_trivially_copyable`) are used.

## Record format

```
offset  size  content
0       2     magic 'R','S' (0x52, 0x53)
2       1     format version (template argument Version)
3       2     payload length (little-endian, sizeof(Payload))
5       N     payload (byte image of Payload)
5+N     2     CRC-16 (little-endian, over magic..payload)
```

The CRC is CRC-16/CCITT-FALSE (polynomial 0x1021, initial value 0xFFFF, no input/output reflection, no final XOR), table-free implementation.

`load()` checks in the order: range → magic (erased state `0xFF,0xFF` is `Empty`, other mismatch is `Corrupt`) → version (`VersionMismatch`) → length (`Corrupt`) → CRC (`Corrupt`). Version is checked before length/CRC so old data whose struct (and length) changed is reported as `VersionMismatch`. In exchange, corruption of the version byte itself also looks like `VersionMismatch`, but the initialization policy is the same either way.

## API

```cpp
#include "ROMstream.h"
#include "ROMstreamAvrEeprom.h"   // AVR internal EEPROM backend (opt-in)

struct Config {
    uint16_t servo_center;
    int16_t  trim;
    uint8_t  mode;
    uint8_t  reserved;
};

romstream::AvrEepromBackend eeprom;
romstream::FixedRecord<romstream::AvrEepromBackend, Config, 0> record(eeprom);

Config config = {1500, 0, 0, 0};   // defaults
switch (record.load(config)) {
case romstream::LoadResult::Ok:
    break;                          // loaded saved values
default:                            // Empty / VersionMismatch / Corrupt etc.
    record.clear();                 // release sticky fail first
    record.save(config);            // initialize with defaults (caller's choice)
    break;
}

config.trim = 5;
record << config;                   // save (writes only changed bytes)
record >> config;                   // load (check good()/last_load_result())
record.erase();                     // back to uninitialized state
```

`LoadResult`: `Ok` / `Empty` (uninitialized) / `VersionMismatch` / `Corrupt` (magic/length/CRC mismatch) / `OutOfRange` / `BackendError`. `save()` / `erase()` return `SaveResult` (`Ok` / `OutOfRange` / `BackendError`).

The backend concept (the bundled Standardstream adapter) is documented in [`src/Standardstream.h`](src/Standardstream.h): a small type with `capacity` (compile-time constant), `read(addr, out)`, `update(addr, value)` (no write if unchanged) and `good()` / `fail()` / `clear()`, taken as a template parameter. No virtual functions. With your own backend type, the core can target non-AVR storage too.

Example: [`examples/RomConfig/`](examples/RomConfig/)

## Backend roadmap

| Target | Status |
| :--- | :--- |
| AVR internal EEPROM | **Implemented** ([`src/ROMstreamAvrEeprom.h`](src/ROMstreamAvrEeprom.h), `eeprom_read_byte` / `eeprom_update_byte` from `avr/eeprom.h`, capacity `E2END+1`). Not verified on hardware |
| ESP32 (Preferences / NVS) | Not implemented. Mapping the key-value store to the address concept (e.g. one slot = one key) is a design decision |
| RP2040 / RP2350 (flash emulation) | Not implemented. Commit timing and sector-erase hiding are needed |
| Nano R4 (data flash) | Not implemented. Starts from checking write granularity / erase units |
| External I2C EEPROM | Not implemented. Expected to be an adapter over Wirestream handling page-boundary splitting and write-cycle waiting (ACK polling) |

## What it does not do (honestly)

- No wear leveling, encryption or compression.
- No atomicity (dual slots) guarantee (see above). Power loss mid-write is detected as `Corrupt`.
- The AVR backend's `update` blocks about 3.3 ms per byte. A `save()` with many changed bytes stalls the control loop that long, so choose save timing on the user side.
- No cross-board format compatibility (padding / byte-order differences).
- No real-hardware verification yet (see below).

## Architectures

`architectures=avr` in `library.properties`: the only implemented backend is AVR internal EEPROM, and the only verified real compile is Arduino Nano (AVR). The core (`ROMstream.h` / `Standardstream.h`) itself is Arduino-independent and could work on other architectures with a custom backend, but that is unverified, so it is not claimed as supported.

## Verification status (recorded in three layers)

| Layer | Content | Result |
| :--- | :--- | :--- |
| 1. Host | [`tests/host_test.cpp`](tests/host_test.cpp) (mock EEPROM with write counter: first-boot Empty, round-trip, 0 writes on identical re-save, at most 3 bytes on 1-byte change, CRC/magic/length corruption, version difference, multiple-record isolation, exact-capacity / out-of-range, backend error, sticky stream operators, version constants) | **All pass** (66 checks, `g++ -std=c++11 -Wall -Wextra -Werror`) |
| 1. Host | ASan + UBSan build (`ROMSTREAM_SANITIZE=1 bash tests/run_host_tests.sh`) | **All pass** (66 checks) |
| 1. Host | Compile-failure checks for oversized `FixedRecord` and non-trivially-copyable payload ([`tests/compile_fail/`](tests/compile_fail/)) | **Confirmed** (rejected by `static_assert`) |
| 2. Real compile | [`examples/RomConfig/`](examples/RomConfig/) for Arduino Nano (`arduino:avr:nano`, AVR core 1.8.8) | **Success** (Flash 2,834 B / 30,720 B, RAM 263 B / 2,048 B, whole sketch including Serial output) |
| 3. Hardware | — | **Not done** |

## Development-internal documents

