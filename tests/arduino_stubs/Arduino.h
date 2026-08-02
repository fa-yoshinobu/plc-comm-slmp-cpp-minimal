#ifndef SLMP_TEST_ARDUINO_H
#define SLMP_TEST_ARDUINO_H

#include <stddef.h>
#include <stdint.h>
#include <string>

class String {
  public:
    String() = default;
    String(const char* value) : value_(value == nullptr ? "" : value) {}

    String& operator=(const char* value) {
        value_ = value == nullptr ? "" : value;
        return *this;
    }

    const char* c_str() const { return value_.c_str(); }

  private:
    std::string value_;
};

class IPAddress {
  public:
    IPAddress() = default;
    explicit IPAddress(const char* value) { fromString(value); }

    bool fromString(const char* value) {
        value_ = value == nullptr ? "" : value;
        if (value_.empty() || value_.find(':') != std::string::npos) return false;
        size_t start = 0U;
        for (int part = 0; part < 4; ++part) {
            const size_t end = part == 3 ? value_.size() : value_.find('.', start);
            if (end == std::string::npos || end == start) return false;
            unsigned int number = 0U;
            for (size_t index = start; index < end; ++index) {
                const char ch = value_[index];
                if (ch < '0' || ch > '9') return false;
                number = number * 10U + static_cast<unsigned int>(ch - '0');
                if (number > 255U) return false;
            }
            start = end + 1U;
        }
        return start == value_.size() + 1U;
    }

    bool operator==(const IPAddress& other) const { return value_ == other.value_; }
    bool operator!=(const IPAddress& other) const { return !(*this == other); }

  private:
    std::string value_;
};

inline uint32_t millis() {
    static uint32_t now = 0U;
    return now++;
}

namespace arduino_test {
inline uint32_t delay_calls = 0U;
inline uint32_t last_delay_ms = 0U;

inline void resetDelayObservations() {
    delay_calls = 0U;
    last_delay_ms = 0U;
}
}  // namespace arduino_test

inline void delay(uint32_t milliseconds) {
    ++arduino_test::delay_calls;
    arduino_test::last_delay_ms = milliseconds;
}

class SerialStub {
  public:
    void begin(unsigned long) {}

    template <typename... Args>
    int printf(const char*, Args...) { return 0; }

    void println(const char*) {}
};

inline SerialStub Serial;

#endif
