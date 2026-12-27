// This file must NOT compile: the payload is not trivially copyable,
// so Record's static_assert rejects it.
#include "ROMstream.h"

struct MockBackend {
    static const uint16_t capacity = 1024;
    bool read(uint16_t, uint8_t &) { return true; }
    bool update(uint16_t, uint8_t) { return true; }
    bool good() const { return true; }
    bool fail() const { return false; }
    void clear() {}
};

struct BadConfig {
    BadConfig() : value(0) {}
    BadConfig(const BadConfig &other) : value(other.value) {}
    uint16_t value;
};

static MockBackend backend;
static romstream::FixedRecord<MockBackend, BadConfig, 0> record(backend);
