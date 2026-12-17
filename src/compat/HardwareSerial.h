#pragma once

#include <cstddef>
#include <cstdint>

inline constexpr uint32_t SERIAL_8N1 = 0x800001c;

class HardwareSerial {
public:
    explicit constexpr HardwareSerial(uint8_t port) : port_(port) {}

    void begin(unsigned long baud, uint32_t config = SERIAL_8N1, int8_t rxPin = -1,
               int8_t txPin = -1);
    void end();
    size_t setRxBufferSize(size_t size);
    int available();
    int availableForWrite();
    int read();
    size_t read(uint8_t* data, size_t size);
    size_t write(uint8_t value);
    size_t write(const uint8_t* data, size_t size);
    explicit operator bool() const;

private:
    uint8_t port_;
};

extern HardwareSerial Serial;
