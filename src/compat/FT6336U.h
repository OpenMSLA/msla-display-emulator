#pragma once

#include <cstdint>

enum TouchStatusEnum { touch = 0, stream, release };

struct TouchPointType {
    TouchStatusEnum status;
    uint16_t x;
    uint16_t y;
};

struct FT6336U_TouchPointType {
    uint8_t touch_count;
    TouchPointType tp[2];
};

class FT6336U {
public:
    FT6336U(uint8_t rst, uint8_t interrupt);
    FT6336U(int8_t sda, int8_t scl, uint8_t rst, uint8_t interrupt);
    virtual ~FT6336U() = default;

    void begin();
    FT6336U_TouchPointType scan();

private:
    FT6336U_TouchPointType points_{0, {{release, 0, 0}, {release, 0, 0}}};
};
