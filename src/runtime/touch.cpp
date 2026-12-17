#include "host.h"

#include <FT6336U.h>
#include <deque>

namespace {
struct Sample {
    uint16_t x = 0;
    uint16_t y = 0;
    bool pressed = false;
};

Sample current;
std::deque<Sample> transitions;
} // namespace

void emulator::setTouch(uint16_t x, uint16_t y, bool pressed) {
    const bool changed = pressed != current.pressed;
    current = {x, y, pressed};
    if (changed) {
        transitions.push_back(current);
    }
}

void emulator::cancelTouch() {
    transitions.clear();
    current.pressed = false;
    transitions.push_back(current);
}

FT6336U::FT6336U(uint8_t, uint8_t) {}

FT6336U::FT6336U(int8_t, int8_t, uint8_t, uint8_t) {}

void FT6336U::begin() {
    points_ = {0, {{release, 0, 0}, {release, 0, 0}}};
}

FT6336U_TouchPointType FT6336U::scan() {
    Sample input = current;
    if (!transitions.empty()) {
        input = transitions.front();
        transitions.pop_front();
    }
    auto& point = points_.tp[0];
    points_.touch_count = input.pressed ? 1 : 0;
    if (input.pressed) {
        point = {point.status == release ? touch : stream, input.x, input.y};
    } else {
        point.status = release;
    }
    return points_;
}
