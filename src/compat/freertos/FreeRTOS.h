#pragma once

#include <cstdint>

using TickType_t = uint32_t;
using BaseType_t = int;
inline constexpr TickType_t portMAX_DELAY = UINT32_MAX;
inline constexpr BaseType_t pdTRUE = 1;
inline constexpr BaseType_t pdFALSE = 0;
