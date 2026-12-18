#pragma once

#include <HardwareSerial.h>
#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

using std::max;
using std::min;

using byte = uint8_t;
using boolean = bool;

class String {
public:
    String() = default;

    String(const char* value) :
        value_(value ? value : "") {}

    explicit String(char value) :
        value_(1, value) {}

    template <class T,
              std::enable_if_t<std::is_integral_v<T> && !std::is_same_v<T, char> &&
                                   !std::is_same_v<T, bool>,
                               int> = 0>
    explicit String(T value, unsigned char base = 10) {
        char buffer[66];
        if (base < 2 || base > 36) {
            base = 10;
        }
        auto result = base == 10 ? std::to_chars(buffer, buffer + sizeof(buffer), value, base)
                                 : std::to_chars(buffer,
                                                 buffer + sizeof(buffer),
                                                 static_cast<std::make_unsigned_t<T>>(value),
                                                 base);
        value_.assign(buffer, result.ptr);
    }

    explicit String(float value, unsigned char decimalPlaces = 2);
    explicit String(double value, unsigned char decimalPlaces = 2);

    const char* c_str() const {
        return value_.c_str();
    }

    unsigned int length() const {
        return static_cast<unsigned int>(value_.size());
    }

    bool isEmpty() const {
        return value_.empty();
    }

    void clear() {
        value_.clear();
    }

    char operator[](unsigned int i) const {
        return i < length() ? value_[i] : '\0';
    }

    bool reserve(unsigned int size) {
        value_.reserve(size);
        return true;
    }

    void remove(unsigned int index, unsigned int count = static_cast<unsigned int>(-1)) {
        if (index < length()) {
            value_.erase(index, count);
        }
    }

    String substring(unsigned int from, unsigned int to = static_cast<unsigned int>(-1)) const {
        if (from > to) {
            std::swap(from, to);
        }
        if (from >= length()) {
            return {};
        }
        return String(value_.substr(from, to - from));
    }

    String& operator+=(const String& value) {
        value_ += value.value_;
        return *this;
    }

    String& operator+=(char value) {
        value_ += value;
        return *this;
    }

    friend String operator+(String left, const String& right) {
        return left += right;
    }

    friend String operator+(String left, char right) {
        return left += right;
    }

    friend bool operator==(const String& left, const String& right) {
        return left.value_ == right.value_;
    }

    friend bool operator!=(const String& left, const String& right) {
        return !(left == right);
    }

private:
    explicit String(std::string value) :
        value_(std::move(value)) {}

    std::string value_;
};

enum note_t : unsigned int {
    NOTE_C,
    NOTE_Cs,
    NOTE_D,
    NOTE_Eb,
    NOTE_E,
    NOTE_F,
    NOTE_Fs,
    NOTE_G,
    NOTE_Gs,
    NOTE_A,
    NOTE_Bb,
    NOTE_B,
    NOTE_MAX
};

unsigned long millis();
unsigned long micros();
void delay(unsigned long ms);
double ledcSetup(uint8_t channel, double frequency, uint8_t resolution);
void ledcAttachPin(uint8_t pin, uint8_t channel);
void ledcWrite(uint8_t channel, uint32_t duty);
uint32_t ledcWriteTone(uint8_t channel, uint32_t frequency);
uint32_t ledcWriteNote(uint8_t channel, note_t note, uint8_t octave);
void tone(uint8_t pin, unsigned int frequency, unsigned long duration = 0);
void noTone(uint8_t pin);
