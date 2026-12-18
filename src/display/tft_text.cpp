#include <TFT_eSPI.h>

#define PROGMEM
#include "../third_party/tft_espi/glcdfont.c"
#undef PROGMEM

namespace {
uint16_t nextCharacter(const char*& text, size_t remaining) {
    const auto first = static_cast<uint8_t>(*text++);
    if ((first & 0xE0) == 0xC0 && remaining > 1) {
        return ((first & 0x1F) << 6) | (static_cast<uint8_t>(*text++) & 0x3F);
    }
    if ((first & 0xF0) == 0xE0 && remaining > 2) {
        const auto second = static_cast<uint8_t>(*text++);
        const auto third = static_cast<uint8_t>(*text++);
        return ((first & 0x0F) << 12) | ((second & 0x3F) << 6) | (third & 0x3F);
    }
    return first;
}
} // namespace

void TFT_eSPI::setTextSize(uint8_t size) {
    textsize = std::clamp<uint8_t>(size, 1, 7);
}

void TFT_eSPI::setTextColor(uint16_t color) {
    textColor_ = textBackground_ = color;
}

void TFT_eSPI::setTextColor(uint16_t color, uint16_t bg, bool) {
    textColor_ = color;
    textBackground_ = bg;
}

int16_t TFT_eSPI::textWidth(const String& text, uint8_t fontId) {
    return textWidth(text.c_str(), fontId);
}

int16_t TFT_eSPI::textWidth(const char* text, uint8_t fontId) {
    return text && fontId == 1 ? static_cast<int16_t>(std::strlen(text) * 6 * textsize) : 0;
}

int16_t TFT_eSPI::fontHeight(int16_t fontId) {
    return fontId == 1 ? 8 * textsize : 0;
}

int16_t TFT_eSPI::drawString(const String& text, int32_t x, int32_t y, uint8_t fontId) {
    return drawString(text.c_str(), x, y, fontId);
}

int16_t TFT_eSPI::drawString(const char* text, int32_t x, int32_t y, uint8_t fontId) {
    if (!text || fontId != 1) {
        return 0;
    }
    const auto w = static_cast<uint16_t>(textWidth(text, fontId));
    const auto h = fontHeight(fontId);
    if (textDatum_ <= R_BASELINE) {
        if (textDatum_ % 3 == 1) {
            x -= w / 2;
        } else if (textDatum_ % 3 == 2) {
            x -= w;
        }
        if (textDatum_ / 3 == 1) {
            y -= h / 2;
        } else if (textDatum_ / 3 == 2) {
            y -= h;
        }
    }
    const auto* end = text + std::strlen(text);
    int32_t advance = 0;
    for (const char* current = text; current < end;) {
        uint16_t c = nextCharacter(current, size_t(end - current));
        if (!c) {
            continue;
        }
        if (c <= 255) {
            if (c > 175) {
                ++c;
            }
            for (int32_t column = 0; column < 6; ++column) {
                const uint8_t bits = column < 5 && c < sizeof(font) / 5 ? font[c * 5 + column] : 0;
                for (int32_t row = 0; row < 8; ++row) {
                    const bool foreground = (bits & (1u << row)) != 0;
                    if (foreground || textBackground_ != textColor_) {
                        fillRect(x + advance + column * textsize,
                                 y + row * textsize,
                                 textsize,
                                 textsize,
                                 foreground ? textColor_ : textBackground_);
                    }
                }
            }
        }
        advance += 6 * textsize;
    }
    return static_cast<int16_t>(advance);
}
