#pragma once

#include <cstdint>

namespace emulator {

struct BuzzerPlaybackInfo {
    double currentFrequency = 0;
    double lastFrequency = 0;
    uint64_t lastDurationMs = 0;
};

void setBuzzerTone(double frequency, double duty = 0.5, uint32_t durationMs = 0);
BuzzerPlaybackInfo buzzerPlaybackInfo();

} // namespace emulator
