// This file must NOT compile: the record does not fit the backend
// capacity, so FixedRecord's static_assert rejects it.
#include "ROMstream.h"

struct MockBackend {
    static const uint16_t capacity = 16;
    bool read(uint16_t, uint8_t &) { return true; }
    bool update(uint16_t, uint8_t) { return true; }
    bool good() const { return true; }
    bool fail() const { return false; }
    void clear() {}
};

struct BigConfig {
    uint8_t data[64];
};

static MockBackend backend;
static romstream::FixedRecord<MockBackend, BigConfig, 0> record(backend);
