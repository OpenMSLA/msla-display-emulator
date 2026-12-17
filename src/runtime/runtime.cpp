#include "host.h"

#include <Arduino.h>
#include <array>
#include <chrono>
#include <cstdio>
#include <deque>
#include <freertos/semphr.h>
#include <thread>

namespace {
using Clock = std::chrono::steady_clock;
const auto bootTime = Clock::now();
constexpr size_t txLimit = 64 * 1024;
emulator::SerialByteCounts serialTotals;

struct SerialPort {
    bool started = false;
    size_t rxLimit = 256;
    std::deque<uint8_t> rx;
    std::deque<uint8_t> tx;
};

SerialPort& port(uint8_t index) {
    static std::array<SerialPort, 256> ports;
    return ports[index];
}

struct PwmChannel {
    uint8_t resolution = 8;
    uint8_t pin = 255;
    uint32_t duty = 0;
};

std::array<PwmChannel, 16> pwm;
} // namespace

HardwareSerial Serial(0);

String::String(float value, unsigned char decimalPlaces)
    : String(static_cast<double>(value), decimalPlaces) {}

String::String(double value, unsigned char decimalPlaces) {
    char buffer[580];
    std::snprintf(buffer, sizeof(buffer), "%.*f", static_cast<int>(decimalPlaces), value);
    value_ = buffer;
}

unsigned long millis() {
    return static_cast<uint32_t>(
        std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - bootTime).count());
}

unsigned long micros() {
    return static_cast<uint32_t>(
        std::chrono::duration_cast<std::chrono::microseconds>(Clock::now() - bootTime).count());
}

void delay(unsigned long ms) {
    std::this_thread::sleep_for(std::chrono::milliseconds(ms));
}

double ledcSetup(uint8_t channel, double frequency, uint8_t resolution) {
    if (channel >= pwm.size() || frequency <= 0 || !resolution || resolution > 20) {
        return 0;
    }
    pwm[channel].resolution = resolution;
    return frequency;
}

void ledcAttachPin(uint8_t pin, uint8_t channel) {
    if (channel < pwm.size()) {
        pwm[channel].pin = pin;
    }
}

void ledcWrite(uint8_t channel, uint32_t duty) {
    if (channel < pwm.size()) {
        pwm[channel].duty = std::min(duty, (1u << pwm[channel].resolution) - 1);
    }
}

uint8_t emulator::backlight() {
    const auto& channel = pwm[0];
    if (channel.pin == 255) {
        return 255;
    }
    const uint32_t maximum = (1u << channel.resolution) - 1;
    return static_cast<uint8_t>((channel.duty * 255 + maximum / 2) / maximum);
}

void HardwareSerial::begin(unsigned long baud, uint32_t, int8_t, int8_t) {
    port(port_).started = baud != 0;
}

void HardwareSerial::end() {
    auto& state = port(port_);
    state.started = false;
    state.rx.clear();
    state.tx.clear();
}

size_t HardwareSerial::setRxBufferSize(size_t size) {
    auto& state = port(port_);
    if (state.started) {
        return 0;
    }
    state.rxLimit = std::max<size_t>(size, 128);
    return state.rxLimit;
}

HardwareSerial::operator bool() const {
    return port(port_).started;
}

int HardwareSerial::available() {
    const auto& state = port(port_);
    return state.started ? static_cast<int>(state.rx.size()) : 0;
}

int HardwareSerial::availableForWrite() {
    return port(port_).started ? 127 : 0;
}

int HardwareSerial::read() {
    uint8_t value;
    return read(&value, 1) == 1 ? value : -1;
}

size_t HardwareSerial::read(uint8_t* data, size_t size) {
    auto& state = port(port_);
    const size_t count = state.started ? std::min(state.rx.size(), size) : 0;
    for (size_t i = 0; i < count; ++i) {
        data[i] = state.rx.front();
        state.rx.pop_front();
    }
    return count;
}

size_t HardwareSerial::write(uint8_t value) {
    return write(&value, 1);
}

size_t HardwareSerial::write(const uint8_t* data, size_t size) {
    auto& state = port(port_);
    if (!state.started || !size) {
        return 0;
    }
    const size_t keep = std::min(size, txLimit);
    while (state.tx.size() + keep > txLimit) {
        state.tx.pop_front();
    }
    state.tx.insert(state.tx.end(), data + (size - keep), data + size);
    if (port_ == 0) {
        serialTotals.tx += size;
    }
    return size;
}

emulator::SerialByteCounts emulator::serialByteCounts() {
    return serialTotals;
}

size_t emulator::serialRxCapacity() {
    const auto& state = port(0);
    return state.started && state.rx.size() < state.rxLimit ? state.rxLimit - state.rx.size() : 0;
}

size_t emulator::injectSerial(const uint8_t* bytes, size_t size) {
    if (!size || size > serialRxCapacity()) {
        return 0;
    }
    auto& rx = port(0).rx;
    rx.insert(rx.end(), bytes, bytes + size);
    serialTotals.rx += size;
    return size;
}

std::vector<uint8_t> emulator::takeSerialOutput() {
    auto& tx = port(0).tx;
    std::vector<uint8_t> bytes(tx.begin(), tx.end());
    tx.clear();
    return bytes;
}

SemaphoreHandle_t xSemaphoreCreateMutex() {
    return new std::timed_mutex;
}

BaseType_t xSemaphoreTake(SemaphoreHandle_t mutex, TickType_t ticks) {
    if (!mutex) {
        return pdFALSE;
    }
    if (ticks == portMAX_DELAY) {
        mutex->lock();
        return pdTRUE;
    }
    return mutex->try_lock_for(std::chrono::milliseconds(ticks)) ? pdTRUE : pdFALSE;
}

BaseType_t xSemaphoreGive(SemaphoreHandle_t mutex) {
    if (!mutex) {
        return pdFALSE;
    }
    mutex->unlock();
    return pdTRUE;
}

void vSemaphoreDelete(SemaphoreHandle_t mutex) {
    delete mutex;
}
