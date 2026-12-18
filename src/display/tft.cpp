#include <TFT_eSPI.h>

namespace {
struct Clip {
    int32_t left;
    int32_t top;
    int32_t right;
    int32_t bottom;
};

Clip clip(int32_t x, int32_t y, int32_t w, int32_t h, int16_t width, int16_t height) {
    if (w <= 0 || h <= 0) {
        return {};
    }
    return {std::max(0, x),
            std::max(0, y),
            static_cast<int32_t>(std::min<int64_t>(width, int64_t(x) + w)),
            static_cast<int32_t>(std::min<int64_t>(height, int64_t(y) + h))};
}

uint16_t byteSwap(uint16_t color) {
    return static_cast<uint16_t>((color << 8) | (color >> 8));
}
} // namespace

TFT_eSPI::TFT_eSPI(int16_t width, int16_t height) :
    nativeWidth_(std::max<int16_t>(0, width)),
    nativeHeight_(std::max<int16_t>(0, height)),
    pixels_(size_t(nativeWidth_) * nativeHeight_) {}

void TFT_eSPI::init(uint8_t) {
    setRotation(rotation_);
}

void TFT_eSPI::setRotation(uint8_t rotation) {
    rotation_ = rotation % 8;
}

int16_t TFT_eSPI::width() const {
    return rotation_ & 1 ? nativeHeight_ : nativeWidth_;
}

int16_t TFT_eSPI::height() const {
    return rotation_ & 1 ? nativeWidth_ : nativeHeight_;
}

bool TFT_eSPI::contains(int32_t x, int32_t y) const {
    return x >= 0 && y >= 0 && x < width() && y < height();
}

std::pair<int32_t, int32_t> TFT_eSPI::panelPosition(int32_t x, int32_t y) const {
    const int32_t xmax = nativeWidth_ - 1;
    const int32_t ymax = nativeHeight_ - 1;
    switch (rotation_) {
        case 1:
            return {xmax - y, x};
        case 2:
            return {xmax - x, ymax - y};
        case 3:
            return {y, ymax - x};
        case 4:
            return {x, ymax - y};
        case 5:
            return {y, x};
        case 6:
            return {xmax - x, y};
        case 7:
            return {xmax - y, ymax - x};
        default:
            return {x, y};
    }
}

size_t TFT_eSPI::index(int32_t x, int32_t y) const {
    const auto [pixelX, pixelY] = panelPosition(x, y);
    return size_t(pixelY) * nativeWidth_ + pixelX;
}

void TFT_eSPI::drawPixel(int32_t x, int32_t y, uint32_t color) {
    if (contains(x, y)) {
        pixels_[index(x, y)] = static_cast<uint16_t>(color);
    }
}

uint16_t TFT_eSPI::readPixel(int32_t x, int32_t y) {
    return contains(x, y) ? pixels_[index(x, y)] : 0;
}

void TFT_eSPI::readRect(int32_t x, int32_t y, int32_t w, int32_t h, uint16_t* data) {
    const auto area = clip(x, y, w, h, width(), height());
    if (!data || area.left >= area.right || area.top >= area.bottom) {
        return;
    }
    for (int32_t row = area.top; row < area.bottom; ++row) {
        auto* line = data + size_t(int64_t(row) - y) * w + (int64_t(area.left) - x);
        for (int32_t col = area.left; col < area.right; ++col) {
            *line++ = byteSwap(pixels_[index(col, row)]);
        }
    }
}

void TFT_eSPI::blit(int32_t x,
                    int32_t y,
                    int32_t w,
                    int32_t h,
                    const uint16_t* data,
                    bool swap,
                    int32_t transparent) {
    const auto area = clip(x, y, w, h, width(), height());
    if (!data || area.left >= area.right || area.top >= area.bottom) {
        return;
    }
    for (int32_t row = area.top; row < area.bottom; ++row) {
        auto* line = data + size_t(int64_t(row) - y) * w + (int64_t(area.left) - x);
        for (int32_t col = area.left; col < area.right; ++col) {
            const uint16_t word = *line++;
            const uint16_t color = swap ? word : byteSwap(word);
            if (color != transparent) {
                pixels_[index(col, row)] = color;
            }
        }
    }
}

void TFT_eSPI::pushRect(int32_t x, int32_t y, int32_t w, int32_t h, uint16_t* data) {
    blit(x, y, w, h, data, false);
}

void TFT_eSPI::pushImage(int32_t x, int32_t y, int32_t w, int32_t h, uint16_t* data) {
    blit(x, y, w, h, data, swapBytes_);
}

void TFT_eSPI::pushImage(int32_t x, int32_t y, int32_t w, int32_t h, const uint16_t* data) {
    blit(x, y, w, h, data, swapBytes_);
}

void TFT_eSPI::pushImage(
    int32_t x, int32_t y, int32_t w, int32_t h, uint16_t* data, uint16_t transparent) {
    blit(x, y, w, h, data, swapBytes_, transparent);
}

void TFT_eSPI::pushImage(
    int32_t x, int32_t y, int32_t w, int32_t h, const uint16_t* data, uint16_t transparent) {
    blit(x, y, w, h, data, swapBytes_, transparent);
}

void TFT_eSPI::fillScreen(uint32_t color) {
    std::fill(pixels_.begin(), pixels_.end(), static_cast<uint16_t>(color));
}

void TFT_eSPI::fillRect(int32_t x, int32_t y, int32_t w, int32_t h, uint32_t color) {
    const auto area = clip(x, y, w, h, width(), height());
    for (int32_t row = area.top; row < area.bottom; ++row) {
        for (int32_t col = area.left; col < area.right; ++col) {
            pixels_[index(col, row)] = static_cast<uint16_t>(color);
        }
    }
}

void TFT_eSPI::drawFastHLine(int32_t x, int32_t y, int32_t w, uint32_t color) {
    fillRect(x, y, w, 1, color);
}

void TFT_eSPI::drawFastVLine(int32_t x, int32_t y, int32_t h, uint32_t color) {
    fillRect(x, y, 1, h, color);
}

uint16_t TFT_eSPI::color565(uint8_t r, uint8_t g, uint8_t b) {
    return static_cast<uint16_t>(((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3));
}

uint16_t TFT_eSPI::alphaBlend(uint8_t alpha, uint16_t fg, uint16_t bg) {
    uint32_t rb = bg & 0xF81F;
    rb += ((fg & 0xF81F) - rb) * (alpha >> 2) >> 6;
    uint32_t g = bg & 0x07E0;
    g += ((fg & 0x07E0) - g) * alpha >> 8;
    return static_cast<uint16_t>((rb & 0xF81F) | (g & 0x07E0));
}

uint16_t TFT_eSPI::drawPixel(int32_t x, int32_t y, uint32_t color, uint8_t alpha, uint32_t bg) {
    if (bg == 0x00FFFFFF) {
        bg = readPixel(x, y);
    }
    const uint16_t mixed =
        alphaBlend(alpha, static_cast<uint16_t>(color), static_cast<uint16_t>(bg));
    drawPixel(x, y, mixed);
    return mixed;
}
