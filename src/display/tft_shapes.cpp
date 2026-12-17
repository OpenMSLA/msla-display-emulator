#include <TFT_eSPI.h>

namespace {
uint8_t sqrtFraction(uint32_t value) {
    if (value > 0x40000000) {
        return 0;
    }
    uint32_t bit = 0x00004000;
    uint32_t result = 0;
    uint32_t shift = 0;
    while (value > bit) {
        bit <<= 2;
        ++shift;
    }
    do {
        const uint32_t candidate = bit + result;
        if (value >= candidate) {
            value -= candidate;
            result = bit + candidate;
        }
        value <<= 1;
    } while (bit >>= 1);
    return static_cast<uint8_t>(result >> shift);
}
} // namespace

void TFT_eSPI::drawRect(int32_t x, int32_t y, int32_t w, int32_t h, uint32_t color) {
    if (w <= 0 || h <= 0) {
        return;
    }
    drawFastHLine(x, y, w, color);
    drawFastHLine(x, y + h - 1, w, color);
    drawFastVLine(x, y + 1, h - 2, color);
    drawFastVLine(x + w - 1, y + 1, h - 2, color);
}

void TFT_eSPI::drawLine(int32_t x0, int32_t y0, int32_t x1, int32_t y1, uint32_t color) {
    const bool steep = std::abs(int64_t(y1) - y0) > std::abs(int64_t(x1) - x0);
    if (steep) {
        std::swap(x0, y0);
        std::swap(x1, y1);
    }
    if (x0 > x1) {
        std::swap(x0, x1);
        std::swap(y0, y1);
    }
    const int64_t dx = int64_t(x1) - x0;
    if (!dx) {
        drawPixel(x0, y0, color);
        return;
    }
    const uint64_t dy = static_cast<uint64_t>(std::abs(int64_t(y1) - y0));
    const int64_t first = std::max(0, x0);
    const int64_t last = std::min<int64_t>(x1, (steep ? height() : width()) - 1);
    const int64_t ystep = y0 < y1 ? 1 : -1;
    for (int64_t x = first; x <= last; ++x) {
        const auto offset = (dy * uint64_t(x - x0) + uint64_t((dx - 1) / 2)) / uint64_t(dx);
        const auto y = int32_t(y0 + ystep * int64_t(offset));
        if (steep) {
            drawPixel(y, int32_t(x), color);
        } else {
            drawPixel(int32_t(x), y, color);
        }
    }
}

void TFT_eSPI::drawCircle(int32_t x, int32_t y, int32_t r, uint32_t color) {
    if (r <= 0) {
        return;
    }
    int32_t dx = 0;
    int32_t dy = r;
    int32_t error = 1 - r;
    while (dx <= dy) {
        drawPixel(x + dx, y + dy, color);
        drawPixel(x - dx, y + dy, color);
        drawPixel(x + dx, y - dy, color);
        drawPixel(x - dx, y - dy, color);
        drawPixel(x + dy, y + dx, color);
        drawPixel(x - dy, y + dx, color);
        drawPixel(x + dy, y - dx, color);
        drawPixel(x - dy, y - dx, color);
        ++dx;
        if (error < 0) {
            error += 2 * dx + 1;
        } else {
            error += 2 * (dx - --dy) + 1;
        }
    }
}

void TFT_eSPI::fillCircle(int32_t x, int32_t y, int32_t r, uint32_t color) {
    if (r < 0) {
        return;
    }
    int32_t offset = 0;
    int32_t span = 1;
    int32_t diameter = r + r;
    int32_t error = -(r >> 1);
    drawFastHLine(x - r, y, diameter + 1, color);
    while (offset < r) {
        if (error >= 0) {
            drawFastHLine(x - offset, y + r, span, color);
            drawFastHLine(x - offset, y - r, span, color);
            diameter -= 2;
            error -= diameter;
            --r;
        }
        span += 2;
        error += span;
        ++offset;
        drawFastHLine(x - r, y + offset, diameter + 1, color);
        drawFastHLine(x - r, y - offset, diameter + 1, color);
    }
}

void TFT_eSPI::fillSmoothCircle(int32_t x, int32_t y, int32_t r, uint32_t color, uint32_t bg) {
    if (r <= 0) {
        return;
    }
    drawFastHLine(x - r, y, 2 * r + 1, color);
    int32_t start = 1;
    const int64_t inner = int64_t(r) * r;
    ++r;
    const int64_t outer = int64_t(r) * r;
    for (int32_t cy = r - 1; cy > 0; --cy) {
        const int64_t dy = r - cy;
        int32_t cx = start;
        for (; cx < r; ++cx) {
            const int64_t dx = r - cx;
            const auto squared = dx * dx + dy * dy;
            if (squared <= inner) {
                break;
            }
            if (squared >= outer) {
                continue;
            }
            const uint8_t alpha =
                static_cast<uint8_t>(~sqrtFraction(static_cast<uint32_t>(squared)));
            if (alpha > 246) {
                break;
            }
            start = cx;
            if (alpha < 9) {
                continue;
            }
            const auto mixed = drawPixel(x + cx - r, y + cy - r, color, alpha, bg);
            if (bg == 0x00FFFFFF) {
                drawPixel(x - cx + r, y + cy - r, color, alpha, bg);
                drawPixel(x - cx + r, y - cy + r, color, alpha, bg);
                drawPixel(x + cx - r, y - cy + r, color, alpha, bg);
            } else {
                drawPixel(x - cx + r, y + cy - r, mixed);
                drawPixel(x - cx + r, y - cy + r, mixed);
                drawPixel(x + cx - r, y - cy + r, mixed);
            }
        }
        const int32_t span = 2 * (r - cx) + 1;
        drawFastHLine(x + cx - r, y + cy - r, span, color);
        drawFastHLine(x + cx - r, y - cy + r, span, color);
    }
}

void TFT_eSPI::fillSmoothRoundRect(int32_t x, int32_t y, int32_t w, int32_t h, int32_t r,
                                   uint32_t color, uint32_t bg) {
    if (w <= 0 || h <= 0) {
        return;
    }
    r = std::clamp(r, 0, std::min(w / 2, h / 2));
    y += r;
    h -= 2 * r;
    fillRect(x, y, w, h, color);
    --h;
    x += r;
    w -= 2 * r + 1;
    const int64_t inner = int64_t(r) * r;
    ++r;
    const int64_t outer = int64_t(r) * r;
    int32_t start = 0;
    for (int32_t cy = r - 1; cy > 0; --cy) {
        const int64_t dy = r - cy;
        int32_t cx = start;
        for (; cx < r; ++cx) {
            const int64_t dx = r - cx;
            const auto squared = dx * dx + dy * dy;
            if (squared <= inner) {
                break;
            }
            if (squared >= outer) {
                continue;
            }
            const uint8_t alpha =
                static_cast<uint8_t>(~sqrtFraction(static_cast<uint32_t>(squared)));
            if (alpha > 246) {
                break;
            }
            start = cx;
            if (alpha < 9) {
                continue;
            }
            drawPixel(x + cx - r, y + cy - r, color, alpha, bg);
            drawPixel(x - cx + r + w, y + cy - r, color, alpha, bg);
            drawPixel(x - cx + r + w, y - cy + r + h, color, alpha, bg);
            drawPixel(x + cx - r, y - cy + r + h, color, alpha, bg);
        }
        const int32_t span = 2 * (r - cx) + 1 + w;
        drawFastHLine(x + cx - r, y + cy - r, span, color);
        drawFastHLine(x + cx - r, y - cy + r + h, span, color);
    }
}
