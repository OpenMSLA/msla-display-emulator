#pragma once

#include <Arduino.h>
#include <User_Setup.h>

#define TFT_ESPI_VERSION "2.5.43"
#define TFT_BLACK 0x0000
#define TFT_NAVY 0x000F
#define TFT_DARKGREEN 0x03E0
#define TFT_DARKCYAN 0x03EF
#define TFT_MAROON 0x7800
#define TFT_PURPLE 0x780F
#define TFT_OLIVE 0x7BE0
#define TFT_LIGHTGREY 0xD69A
#define TFT_DARKGREY 0x7BEF
#define TFT_BLUE 0x001F
#define TFT_GREEN 0x07E0
#define TFT_CYAN 0x07FF
#define TFT_RED 0xF800
#define TFT_MAGENTA 0xF81F
#define TFT_YELLOW 0xFFE0
#define TFT_WHITE 0xFFFF
#define TFT_ORANGE 0xFDA0
#define TFT_GREENYELLOW 0xB7E0
#define TFT_PINK 0xFE19
#define TFT_BROWN 0x9A60
#define TFT_GOLD 0xFEA0
#define TFT_SILVER 0xC618
#define TFT_SKYBLUE 0x867D
#define TFT_VIOLET 0x915C
#define TFT_TRANSPARENT 0x0120

#define TL_DATUM 0
#define TC_DATUM 1
#define TR_DATUM 2
#define ML_DATUM 3
#define CL_DATUM 3
#define MC_DATUM 4
#define CC_DATUM 4
#define MR_DATUM 5
#define CR_DATUM 5
#define BL_DATUM 6
#define BC_DATUM 7
#define BR_DATUM 8
#define L_BASELINE 9
#define C_BASELINE 10
#define R_BASELINE 11

class TFT_eSPI {
public:
    TFT_eSPI(int16_t width = TFT_WIDTH, int16_t height = TFT_HEIGHT);
    virtual ~TFT_eSPI() = default;

    void init(uint8_t tc = 0);

    void begin(uint8_t tc = 0) {
        init(tc);
    }

    void setRotation(uint8_t rotation);

    uint8_t getRotation() const {
        return rotation_;
    }

    std::pair<int32_t, int32_t> panelPosition(int32_t x, int32_t y) const;
    virtual int16_t width() const;
    virtual int16_t height() const;

    virtual void drawPixel(int32_t x, int32_t y, uint32_t color);
    uint16_t
    drawPixel(int32_t x, int32_t y, uint32_t color, uint8_t alpha, uint32_t bg = 0x00FFFFFF);
    uint16_t readPixel(int32_t x, int32_t y);
    void readRect(int32_t x, int32_t y, int32_t w, int32_t h, uint16_t* data);
    void pushRect(int32_t x, int32_t y, int32_t w, int32_t h, uint16_t* data);
    void pushImage(int32_t x, int32_t y, int32_t w, int32_t h, uint16_t* data);
    void pushImage(int32_t x, int32_t y, int32_t w, int32_t h, const uint16_t* data);
    void
    pushImage(int32_t x, int32_t y, int32_t w, int32_t h, uint16_t* data, uint16_t transparent);
    void pushImage(
        int32_t x, int32_t y, int32_t w, int32_t h, const uint16_t* data, uint16_t transparent);

    void setSwapBytes(bool swap) {
        swapBytes_ = swap;
    }

    bool getSwapBytes() const {
        return swapBytes_;
    }

    void fillScreen(uint32_t color);
    virtual void fillRect(int32_t x, int32_t y, int32_t w, int32_t h, uint32_t color);
    void drawRect(int32_t x, int32_t y, int32_t w, int32_t h, uint32_t color);
    virtual void drawFastHLine(int32_t x, int32_t y, int32_t w, uint32_t color);
    virtual void drawFastVLine(int32_t x, int32_t y, int32_t h, uint32_t color);
    virtual void drawLine(int32_t x0, int32_t y0, int32_t x1, int32_t y1, uint32_t color);
    void drawCircle(int32_t x, int32_t y, int32_t r, uint32_t color);
    void fillCircle(int32_t x, int32_t y, int32_t r, uint32_t color);
    void
    fillSmoothCircle(int32_t x, int32_t y, int32_t r, uint32_t color, uint32_t bg = 0x00FFFFFF);
    void fillSmoothRoundRect(int32_t x,
                             int32_t y,
                             int32_t w,
                             int32_t h,
                             int32_t r,
                             uint32_t color,
                             uint32_t bg = 0x00FFFFFF);

    void setTextSize(uint8_t size);
    void setTextColor(uint16_t color);
    void setTextColor(uint16_t color, uint16_t bg, bool fillBg = false);

    void setTextDatum(uint8_t datum) {
        textDatum_ = datum;
    }

    uint8_t getTextDatum() const {
        return textDatum_;
    }

    int16_t textWidth(const String& text, uint8_t font = 1);
    int16_t textWidth(const char* text, uint8_t font = 1);
    int16_t fontHeight(int16_t font = 1);
    int16_t drawString(const String& text, int32_t x, int32_t y, uint8_t font = 1);
    int16_t drawString(const char* text, int32_t x, int32_t y, uint8_t font = 1);

    static uint16_t color565(uint8_t r, uint8_t g, uint8_t b);
    static uint16_t alphaBlend(uint8_t alpha, uint16_t fg, uint16_t bg);

    void startWrite() {}

    void endWrite() {}

    uint8_t textsize = 1;

private:
    bool contains(int32_t x, int32_t y) const;
    size_t index(int32_t x, int32_t y) const;
    void blit(int32_t x,
              int32_t y,
              int32_t w,
              int32_t h,
              const uint16_t* data,
              bool swap,
              int32_t transparent = -1);

    int16_t nativeWidth_;
    int16_t nativeHeight_;
    std::vector<uint16_t> pixels_;
    uint8_t rotation_ = 0;
    bool swapBytes_ = false;
    uint8_t textDatum_ = TL_DATUM;
    uint16_t textColor_ = TFT_WHITE;
    uint16_t textBackground_ = TFT_BLACK;
};
