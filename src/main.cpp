#include "runtime/buzzer_audio.h"
#include "runtime/host.h"
#include "window/serial_panel.h"

#include <SFML/Graphics.hpp>
#include <TFT_eSPI.h>
#include <algorithm>
#include <cmath>
#include <filesystem>
#include <sstream>
#include <stdexcept>
#include <string>
#include <windows.h>

extern TFT_eSPI tft;
void setup();
void loop();

namespace {

constexpr unsigned canvasWidth = 840;
constexpr unsigned canvasHeight = 520;
constexpr float serialLeft = 524;
constexpr float zoomStep = 25;
constexpr float minimumZoom = 25;
const sf::FloatRect screenArea(20, 72, 484, 398);
const sf::FloatRect zoomOutButton(350, 26, 32, 26);
const sf::FloatRect zoomInButton(462, 26, 32, 26);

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

void fitCanvas(sf::RenderWindow& window) {
    const auto size = window.getSize();
    if (!size.x || !size.y) {
        return;
    }
    if (size.x >= canvasWidth && size.y >= canvasHeight) {
        window.setView(sf::View(sf::FloatRect({0, 0}, sf::Vector2f(size))));
        return;
    }
    const float scale = std::min(float(size.x) / canvasWidth, float(size.y) / canvasHeight);
    const float width = canvasWidth * scale / size.x;
    const float height = canvasHeight * scale / size.y;
    sf::View view(sf::FloatRect(0, 0, canvasWidth, canvasHeight));
    view.setViewport({(1 - width) / 2, (1 - height) / 2, width, height});
    window.setView(view);
}

class DisplayView {
public:
    void resize(sf::Vector2f canvas) {
        canvas_ = canvas;
    }

    float serialPanelLeft() const {
        return serialLeft + std::max(0.f, std::ceil(bounds().width) - screenArea.width);
    }

    bool clickZoom(sf::Vector2f point) {
        const bool zoomOut = zoomOutButton.contains(point);
        const bool zoomIn = zoomInButton.contains(point);
        if (!zoomOut && !zoomIn) {
            return false;
        }
        const float current = zoom();
        if (zoomOut && current > minimumZoom) {
            zoomPercent_ = std::max(minimumZoom, (std::ceil(current / zoomStep) - 1) * zoomStep);
            cancel();
        } else if (zoomIn && current < maxZoom()) {
            zoomPercent_ = (std::floor(current / zoomStep) + 1) * zoomStep;
            cancel();
        }
        return true;
    }

    void drawZoom(sf::RenderTarget& target, const sf::Font& font) const {
        const auto textColor = sf::Color(236, 241, 247);
        const auto drawCentered = [&](const std::string& label, sf::FloatRect rect,
                                      sf::Color color) {
            sf::Text text(label, font, 14);
            const auto ink = text.getLocalBounds();
            text.setPosition(std::round(rect.left + (rect.width - ink.width) / 2 - ink.left),
                             std::round(rect.top + (rect.height - ink.height) / 2 - ink.top));
            text.setFillColor(color);
            target.draw(text);
        };
        const auto drawButton = [&](sf::FloatRect rect, const std::string& label, bool enabled) {
            sf::RectangleShape button({rect.width, rect.height});
            button.setPosition(rect.left, rect.top);
            button.setFillColor(enabled ? sf::Color(46, 65, 85) : sf::Color(27, 36, 48));
            target.draw(button);
            drawCentered(label, rect, enabled ? textColor : sf::Color(126, 143, 160));
        };

        const float current = zoom();
        drawButton(zoomOutButton, "-", current > minimumZoom);
        drawButton(zoomInButton, "+", current < maxZoom());
        drawCentered(std::to_string(std::lround(current)) + "%", {382, 26, 80, 26}, textColor);
    }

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
    float availableHeight() const {
        return screenArea.height + canvas_.y - canvasHeight;
    }

    float maxZoom() const {
        const float width = screenArea.width + canvas_.x - canvasWidth;
        const int w = tft.width();
        const int h = tft.height();
        return (w > 0 && h > 0) ? 100 * std::min(width / w, availableHeight() / h) : 0;
    }

    float zoom() const {
        return std::min(zoomPercent_, maxZoom());
    }

    sf::FloatRect bounds() const {
        const float scale = zoom() / 100;
        const float width = tft.width() * scale;
        const float height = tft.height() * scale;
        const float left = screenArea.left + std::max(0.f, screenArea.width - width) / 2;
        return {left, screenArea.top + (availableHeight() - height) / 2, width, height};
    }

    sf::Vector2f canvas_{canvasWidth, canvasHeight};
    float zoomPercent_ = 100;
    sf::Texture texture_;
    std::vector<sf::Uint8> rgba_;
    uint16_t rawX_ = 0;
    uint16_t rawY_ = 0;
    bool pressed_ = false;
};

void layoutWindow(sf::RenderWindow& window, DisplayView& screen, emulator::SerialPanel& serial) {
    const auto canvas = window.getView().getSize();
    screen.resize(canvas);
    serial.resize(canvas, screen.serialPanelLeft());
}

void processEvent(sf::RenderWindow& window, const sf::Event& event, DisplayView& screen,
                  emulator::SerialPanel& serial) {
    switch (event.type) {
        case sf::Event::Closed:
            window.close();
            break;
        case sf::Event::Resized:
            fitCanvas(window);
            layoutWindow(window, screen, serial);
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
                if (screen.clickZoom(point)) {
                    serial.blur();
                    layoutWindow(window, screen, serial);
                } else if (!serial.click(point)) {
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
    fitCanvas(window);
    DisplayView screen;
    setup();
    serial.afterFirmware();
    layoutWindow(window, screen, serial);

    sf::Text performance("FPS --  |  loop() -- us", serial.font(), 15);
    performance.setPosition(20, 20);
    performance.setFillColor(sf::Color(236, 241, 247));

    sf::Text serialStats("Serial TX 0 B  |  RX 0 B", serial.font(), 14);
    serialStats.setPosition(20, 44);
    serialStats.setFillColor(sf::Color(97, 209, 195));

    sf::Text buzzerStatus("Buzzer: off", serial.font(), 14);
    buzzerStatus.setFillColor(sf::Color(236, 241, 247));
    sf::Text buzzerHistory("Last: --", serial.font(), 14);
    buzzerHistory.setFillColor(sf::Color(236, 241, 247));

    sf::Clock sampleClock;
    sf::Clock loopClock;
    sf::Time totalLoopTime;
    unsigned frames = 0;
    emulator::SerialByteCounts shownCounts;
    emulator::BuzzerPlaybackInfo shownBuzzer;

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

        const auto buzzer = emulator::buzzerPlaybackInfo();
        if (buzzer.currentFrequency != shownBuzzer.currentFrequency) {
            std::ostringstream label;
            label << "Buzzer: ";
            if (buzzer.currentFrequency) {
                label << buzzer.currentFrequency << " Hz";
            } else {
                label << "off";
            }
            buzzerStatus.setString(label.str());
        }
        if (buzzer.lastFrequency != shownBuzzer.lastFrequency ||
            buzzer.lastDurationMs != shownBuzzer.lastDurationMs) {
            std::ostringstream label;
            label << "Last: ";
            if (buzzer.lastFrequency) {
                label << buzzer.lastFrequency << " Hz / " << buzzer.lastDurationMs << " ms";
            } else {
                label << "--";
            }
            buzzerHistory.setString(label.str());
        }
        shownBuzzer = buzzer;
        const auto& view = window.getView();
        const float bottom = view.getCenter().y + view.getSize().y / 2;
        buzzerStatus.setPosition(20, bottom - 42);
        buzzerHistory.setPosition(20, bottom - 24);

        serial.resize(view.getSize(), screen.serialPanelLeft());
        window.clear(sf::Color(11, 16, 23));
        screen.draw(window);
        screen.drawZoom(window, serial.font());
        serial.draw(window);
        window.draw(performance);
        window.draw(serialStats);
        window.draw(buzzerStatus);
        window.draw(buzzerHistory);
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
