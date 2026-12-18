#pragma once

#include "../runtime/com_port.h"
#include "packet_journal.h"

#include <SFML/Graphics.hpp>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace emulator {

class SerialPanel {
public:
    explicit SerialPanel(const std::filesystem::path& fontPath);

    void resize(sf::Vector2f canvasSize, float left);
    bool click(sf::Vector2f point);
    void scroll(sf::Vector2f point, float delta);
    bool textEntered(sf::Uint32 character);
    bool keyPressed(sf::Keyboard::Key key);
    void blur();
    void beforeFirmware();
    void afterFirmware();
    void draw(sf::RenderTarget& target) const;

    const sf::Font& font() const {
        return font_;
    }

private:
    void drawText(sf::RenderTarget& target,
                  const sf::String& text,
                  sf::Vector2f position,
                  unsigned size,
                  sf::Color color) const;
    void drawStatus(sf::RenderTarget& target) const;
    void drawHistory(sf::RenderTarget& target) const;
    void drawSelector(sf::RenderTarget& target) const;
    void refreshPorts();
    void clickSelector(sf::Vector2f point);
    void startOpen(bool automatic = false);
    void finishOpen();
    void disconnect();
    bool canConnect() const;
    bool canDisconnect() const;
    void pumpCom(size_t capacity);
    void clearHistory();
    void updateHistory();
    size_t historyLines() const;
    void injectInput();
    void injectReply();
    bool injectManual(const uint8_t* bytes, size_t size);

    struct PortOpen;

    struct Layout {
        sf::FloatRect panel;
        sf::FloatRect portButton;
        sf::FloatRect clearButton;
        sf::FloatRect historyBox;
        sf::FloatRect inputBox;
        sf::FloatRect sendButton;
        sf::FloatRect replyButton;
        sf::FloatRect selectorBox;
        sf::FloatRect portList;
        sf::FloatRect refreshButton;
        sf::FloatRect connectButton;
        sf::FloatRect disconnectButton;
        size_t visibleLines;
        size_t logColumns;
    };

    Layout layout_{};
    std::vector<char> fontBytes_;
    sf::Font font_;
    std::unique_ptr<ComPort> port_;
    std::shared_ptr<PortOpen> opening_;
    std::string openError_;
    PacketJournal journal_;
    std::vector<uint8_t> received_;
    std::vector<std::wstring> ports_;
    std::wstring selectedPort_;
    std::string listError_;
    size_t firstPort_ = 0;
    bool selectingPort_ = false;
    size_t hiddenEntries_ = 0;
    uintptr_t hiddenTail_ = 0;
    uintptr_t hiddenBytes_ = 0;
    std::optional<size_t> firstLogLine_;
    std::string input_;
    std::string status_;
    bool editing_ = false;
};

} // namespace emulator
