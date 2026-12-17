#include "runtime/host.h"
#include "window/serial_panel.h"

#include <SFML/Graphics.hpp>
#include <TFT_eSPI.h>
#include <algorithm>
#include <cmath>
#include <filesystem>
#include <stdexcept>
#include <string>
#include <windows.h>

extern TFT_eSPI tft;
void setup();
void loop();

namespace {

constexpr unsigned canvasWidth = 840;
constexpr unsigned canvasHeight = 520;
const sf::FloatRect screenArea(20, 72, 484, 398);

std::filesystem::path executableDirectory() {
    std::wstring path(32768, L'\0');
    const auto length = GetModuleFileNameW(nullptr, path.data(), DWORD(path.size()));
    if (length == 0 || length >= path.size()) {
        throw std::runtime_error("Cannot determine the executable directory.");
    }
    path.resize(length);
    return std::filesystem::path(path).parent_path();
}

std::filesystem::path panelFont() {
    std::wstring path(32768, L'\0');
    const auto length = GetWindowsDirectoryW(path.data(), UINT(path.size()));
    if (length == 0 || length >= path.size()) {
        throw std::runtime_error("Cannot locate Windows fonts.");
    }
    path.resize(length);
    const auto fonts = std::filesystem::path(path) / L"Fonts";
    const auto monospace = fonts / L"consola.ttf";
    return std::filesystem::exists(monospace) ? monospace : fonts / L"cour.ttf";
}

void fitCanvas(sf::RenderWindow& window, emulator::SerialPanel& serial) {
    const auto size = window.getSize();
    if (!size.x || !size.y) {
        return;
    }
    if (size.x >= canvasWidth && size.y >= canvasHeight) {
        const sf::Vector2f pixels(size);
        window.setView(sf::View(sf::FloatRect({0, 0}, pixels)));
        serial.resize(pixels);
        return;
    }
    const float scale = std::min(float(size.x) / canvasWidth, float(size.y) / canvasHeight);
    const float width = canvasWidth * scale / size.x;
    const float height = canvasHeight * scale / size.y;
    sf::View view(sf::FloatRect(0, 0, canvasWidth, canvasHeight));
    view.setViewport({(1 - width) / 2, (1 - height) / 2, width, height});
    window.setView(view);
    serial.resize(view.getSize());
}

class DisplayView {
public:
    void draw(sf::RenderTarget& target) {
        const auto w = tft.width();
        const auto h = tft.height();
        if (w <= 0 || h <= 0) {
            return;
        }
        if (texture_.getSize() != sf::Vector2u(unsigned(w), unsigned(h))) {
            if (!texture_.create(unsigned(w), unsigned(h))) {
                throw std::runtime_error("Cannot allocate the display texture.");
            }
            texture_.setSmooth(false);
            rgba_.resize(size_t(w) * h * 4);
        }

        size_t i = 0;
        for (int32_t y = 0; y < h; ++y) {
            for (int32_t x = 0; x < w; ++x) {
                const uint16_t color = tft.readPixel(x, y);
                const unsigned r = (color >> 11) & 31;
                const unsigned g = (color >> 5) & 63;
                const unsigned b = color & 31;
                rgba_[i++] = sf::Uint8((r << 3) | (r >> 2));
                rgba_[i++] = sf::Uint8((g << 2) | (g >> 4));
                rgba_[i++] = sf::Uint8((b << 3) | (b >> 2));
                rgba_[i++] = 255;
            }
        }
        texture_.update(rgba_.data());

        const auto rect = bounds();
        sf::RectangleShape bezel({rect.width + 8, rect.height + 8});
        bezel.setPosition(rect.left - 4, rect.top - 4);
        bezel.setFillColor(sf::Color(46, 65, 85));
        target.draw(bezel);

        sf::Sprite screen(texture_);
        screen.setPosition(rect.left, rect.top);
        screen.setScale(rect.width / w, rect.height / h);
        const auto level = emulator::backlight();
        screen.setColor({level, level, level});
        target.draw(screen);
    }

    void press(sf::Vector2f point) {
        if (bounds().contains(point)) {
            pressed_ = true;
            move(point);
        }
    }

    void move(sf::Vector2f point) {
        if (!pressed_) {
            return;
        }
        const auto rect = bounds();
        if (!rect.contains(point)) {
            release();
            return;
        }
        const int32_t x = std::clamp(int32_t((point.x - rect.left) * tft.width() / rect.width), 0,
                                     tft.width() - 1);
        const int32_t y = std::clamp(int32_t((point.y - rect.top) * tft.height() / rect.height), 0,
                                     tft.height() - 1);
        const auto [panelX, panelY] = tft.panelPosition(x, y);
        rawX_ = static_cast<uint16_t>(panelX + 1);
        rawY_ = static_cast<uint16_t>(panelY);
        emulator::setTouch(rawX_, rawY_, true);
    }

    void release() {
        if (pressed_) {
            emulator::setTouch(rawX_, rawY_, false);
            pressed_ = false;
        }
    }

    void cancel() {
        emulator::cancelTouch();
        pressed_ = false;
    }

private:
    sf::FloatRect bounds() const {
        const float w = tft.width();
        const float h = tft.height();
        if (w <= 0 || h <= 0) {
            return {};
        }
        const float scale = std::min({screenArea.width / w, screenArea.height / h, 1.f});
        const float width = w * scale;
        const float height = h * scale;
        return {screenArea.left + (screenArea.width - width) / 2,
                screenArea.top + (screenArea.height - height) / 2, width, height};
    }

    sf::Texture texture_;
    std::vector<sf::Uint8> rgba_;
    uint16_t rawX_ = 0;
    uint16_t rawY_ = 0;
    bool pressed_ = false;
};

void processEvent(sf::RenderWindow& window, const sf::Event& event, DisplayView& screen,
                  emulator::SerialPanel& serial) {
    switch (event.type) {
        case sf::Event::Closed:
            window.close();
            break;
        case sf::Event::Resized:
            fitCanvas(window, serial);
            screen.cancel();
            break;
        case sf::Event::LostFocus:
            screen.cancel();
            serial.blur();
            break;
        case sf::Event::MouseButtonPressed:
            if (event.mouseButton.button == sf::Mouse::Left) {
                const auto point =
                    window.mapPixelToCoords({event.mouseButton.x, event.mouseButton.y});
                if (!serial.click(point)) {
                    screen.press(point);
                }
            }
            break;
        case sf::Event::MouseWheelScrolled:
            if (event.mouseWheelScroll.wheel == sf::Mouse::VerticalWheel) {
                const auto point =
                    window.mapPixelToCoords({event.mouseWheelScroll.x, event.mouseWheelScroll.y});
                serial.scroll(point, event.mouseWheelScroll.delta);
            }
            break;
        case sf::Event::MouseButtonReleased:
            if (event.mouseButton.button == sf::Mouse::Left) {
                screen.release();
            }
            break;
        case sf::Event::MouseMoved:
            screen.move(window.mapPixelToCoords({event.mouseMove.x, event.mouseMove.y}));
            break;
        case sf::Event::TextEntered:
            serial.textEntered(event.text.unicode);
            break;
        case sf::Event::KeyPressed:
            serial.keyPressed(event.key.code);
            break;
        default:
            break;
    }
}

int run() {
    const auto dataRoot = executableDirectory() / L"data";
    if (!std::filesystem::is_directory(dataRoot)) {
        throw std::runtime_error("The data directory must be beside the executable.");
    }
    emulator::setDataRoot(dataRoot);

    sf::RenderWindow window(sf::VideoMode(canvasWidth, canvasHeight), "OpenMSLA Display Emulator");
    window.setFramerateLimit(120);

    emulator::SerialPanel serial(panelFont());
    fitCanvas(window, serial);
    DisplayView screen;
    setup();
    serial.afterFirmware();

    sf::Text performance("FPS --  |  loop() -- us", serial.font(), 15);
    performance.setPosition(20, 20);
    performance.setFillColor(sf::Color(236, 241, 247));

    sf::Text serialStats("Serial TX 0 B  |  RX 0 B", serial.font(), 14);
    serialStats.setPosition(20, 44);
    serialStats.setFillColor(sf::Color(97, 209, 195));

    sf::Clock sampleClock;
    sf::Clock loopClock;
    sf::Time totalLoopTime;
    unsigned frames = 0;
    emulator::SerialByteCounts shownCounts;

    while (window.isOpen()) {
        sf::Event event{};
        while (window.pollEvent(event)) {
            processEvent(window, event, screen, serial);
            if (!window.isOpen()) {
                return 0;
            }
        }
        serial.beforeFirmware();
        loopClock.restart();
        loop();
        totalLoopTime += loopClock.getElapsedTime();
        serial.afterFirmware();

        const auto counts = emulator::serialByteCounts();
        if (counts.tx != shownCounts.tx || counts.rx != shownCounts.rx) {
            serialStats.setString("Serial TX " + std::to_string(counts.tx) + " B  |  RX " +
                                  std::to_string(counts.rx) + " B");
            shownCounts = counts;
        }

        window.clear(sf::Color(11, 16, 23));
        screen.draw(window);
        serial.draw(window);
        window.draw(performance);
        window.draw(serialStats);
        window.display();

        ++frames;
        const auto elapsed = sampleClock.getElapsedTime();
        if (elapsed >= sf::milliseconds(500)) {
            const auto fps = std::lround(frames / elapsed.asSeconds());
            const auto average = std::lround(double(totalLoopTime.asMicroseconds()) / frames);
            performance.setString("FPS " + std::to_string(fps) + "  |  loop() " +
                                  std::to_string(average) + " us");
            sampleClock.restart();
            totalLoopTime = sf::Time::Zero;
            frames = 0;
        }
    }
    return 0;
}

} // namespace

int main() {
    try {
        return run();
    } catch (const std::exception& error) {
        MessageBoxA(nullptr, error.what(), "OpenMSLA Display Emulator", MB_OK | MB_ICONERROR);
        return 1;
    }
}
