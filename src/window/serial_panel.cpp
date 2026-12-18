#include "serial_panel.h"

#include "../runtime/host.h"
#include "../runtime/serial_preference.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <config.h>
#include <fstream>
#include <iterator>
#include <stdexcept>
#include <windows.h>

namespace emulator {
namespace {

const sf::Color titleColor(236, 241, 247);
const sf::Color textColor(190, 204, 219);
const sf::Color accentColor(97, 209, 195);
const sf::Color errorColor(251, 169, 135);
const sf::Color buttonColor(46, 65, 85);
const sf::Color fieldColor(13, 19, 28);

constexpr unsigned logFontSize = 13;
constexpr float logLineHeight = 18.f;
constexpr size_t visiblePorts = 7;
constexpr float portRowHeight = 25.f;
constexpr size_t maxInput = 3072;
constexpr std::array<uint8_t, 6> statusReply{0xFF, 0x55, 0x01, 0x00, 0x0B, 0x31};

void block(sf::RenderTarget& target, const sf::FloatRect& rect, sf::Color color) {
    sf::RectangleShape shape({rect.width, rect.height});
    shape.setPosition(rect.left, rect.top);
    shape.setFillColor(color);
    target.draw(shape);
}

int hexDigit(sf::Uint32 c) {
    if (c >= '0' && c <= '9') {
        return int(c - '0');
    }
    if (c >= 'A' && c <= 'F') {
        return 10 + int(c - 'A');
    }
    if (c >= 'a' && c <= 'f') {
        return 10 + int(c - 'a');
    }
    return -1;
}

const char* directionLabel(SerialDirection direction) {
    switch (direction) {
        case SerialDirection::Tx:
            return "TX     ";
        case SerialDirection::ComRx:
            return "RX COM ";
        case SerialDirection::ManualRx:
            return "RX MAN ";
    }
    return "       ";
}

const char* diagnosticLabel(PacketKind kind) {
    switch (kind) {
        case PacketKind::BadCrc:
            return "[bad CRC]";
        case PacketKind::Raw:
            return "[raw]";
        case PacketKind::Incomplete:
            return "[incomplete]";
        default:
            return "";
    }
}

size_t bytesPerLine(size_t columns, size_t prefix) {
    return columns >= prefix + 2 ? (columns - prefix + 1) / 3 : 1;
}

size_t firstLineBytes(const PacketJournalEntry& entry, size_t columns) {
    const auto prefix = std::string_view(directionLabel(entry.direction)).size();
    const auto diagnostic = std::string_view(diagnosticLabel(entry.kind));
    return bytesPerLine(columns, prefix + (diagnostic.empty() ? 0 : diagnostic.size() + 1));
}

size_t lineCount(const PacketJournalEntry& entry, size_t columns) {
    const auto rest =
        entry.bytes.size() - std::min(firstLineBytes(entry, columns), entry.bytes.size());
    const auto perLine = bytesPerLine(columns, 7);
    return 1 + (rest + perLine - 1) / perLine;
}

std::string logLine(const PacketJournalEntry& entry, size_t line, size_t columns) {
    std::string text = line == 0 ? directionLabel(entry.direction) : "       ";
    if (entry.kind != PacketKind::Frame && line == 0) {
        text += diagnosticLabel(entry.kind);
        text += ' ';
    }
    constexpr char digits[] = "0123456789ABCDEF";
    const auto first = firstLineBytes(entry, columns);
    const auto perLine = bytesPerLine(columns, 7);
    const size_t start = line == 0 ? 0 : first + (line - 1) * perLine;
    const size_t count = line == 0 ? first : perLine;
    const size_t end = std::min(start + count, entry.bytes.size());
    for (size_t i = start; i < end; ++i) {
        if (i != start) {
            text += ' ';
        }
        text += digits[entry.bytes[i] >> 4];
        text += digits[entry.bytes[i] & 15];
    }
    return text;
}

size_t lastPage(size_t count, size_t visible) {
    return count - std::min(count, visible);
}

size_t moveOffset(size_t current, size_t last, float delta) {
    const auto steps = static_cast<size_t>(std::ceil(std::abs(delta)));
    return delta > 0 ? current - std::min(steps, current) : std::min(current + steps, last);
}

sf::String fromUtf8(const std::string& text) {
    return sf::String::fromUtf8(text.begin(), text.end());
}

} // namespace

struct SerialPanel::PortOpen {
    std::wstring name;
    std::unique_ptr<ComPort> port;
    std::atomic_bool ready{false};
    std::vector<uint8_t> startupTx;
    bool automatic = false;
    bool startupOverflow = false;
    bool failed = false;
    bool canceled = false;

    static void CALLBACK run(PTP_CALLBACK_INSTANCE instance, void* context) {
        std::unique_ptr<std::shared_ptr<PortOpen>> owner(
            static_cast<std::shared_ptr<PortOpen>*>(context));
        auto& request = **owner;
        CallbackMayRunLong(instance);
        try {
            request.port->open(request.name, ORCHESTRATOR_SERIAL_BAUD_RATE);
        } catch (...) {
            request.failed = true;
        }
        request.ready.store(true, std::memory_order_release);
    }
};

SerialPanel::SerialPanel(const std::filesystem::path& fontPath) :
    port_(std::make_unique<ComPort>()) {
    std::ifstream fontFile(fontPath, std::ios::binary);
    fontBytes_.assign(std::istreambuf_iterator<char>(fontFile), std::istreambuf_iterator<char>());
    if (fontBytes_.empty() || !font_.loadFromMemory(fontBytes_.data(), fontBytes_.size())) {
        throw std::runtime_error("Cannot load a Windows font for the serial panel.");
    }
    selectedPort_ = loadSerialPort();
    if (!selectedPort_.empty()) {
        startOpen(true);
    }
}

void SerialPanel::resize(sf::Vector2f canvasSize, float left) {
    const auto right = canvasSize.x - 36;
    const auto bottom = canvasSize.y - 20;
    const sf::FloatRect panel(left, 20, canvasSize.x - left - 20, canvasSize.y - 40);
    if (layout_.panel == panel) {
        return;
    }
    const auto contentLeft = left + 16;
    layout_.panel = panel;
    layout_.portButton = {right - 84, 30, 84, 25};
    layout_.clearButton = {right - 60, 87, 60, 25};
    layout_.historyBox = {contentLeft, 118, right - contentLeft, bottom - 270};
    layout_.inputBox = {contentLeft, bottom - 109, right - contentLeft, 31};
    layout_.sendButton = {contentLeft, bottom - 69, 76, 29};
    layout_.replyButton = {contentLeft + 86, bottom - 69, 178, 29};
    layout_.selectorBox = {left + 12, 109, 272, 245};
    layout_.portList = {left + 20, 130, 256, 175};
    layout_.refreshButton = {left + 20, 318, 72, 26};
    layout_.connectButton = {left + 96, 318, 80, 26};
    layout_.disconnectButton = {left + 180, 318, 96, 26};
    layout_.visibleLines = static_cast<size_t>((layout_.historyBox.height - 14) / logLineHeight);
    const float advance = font_.getGlyph('0', logFontSize, false).advance;
    layout_.logColumns = static_cast<size_t>((layout_.historyBox.width - 18) / advance);
    if (firstLogLine_) {
        const auto last = lastPage(historyLines(), layout_.visibleLines);
        if (*firstLogLine_ >= last) {
            firstLogLine_.reset();
        }
    }
}

bool SerialPanel::click(sf::Vector2f point) {
    editing_ = false;
    if (selectingPort_) {
        clickSelector(point);
        return true;
    }
    if (layout_.portButton.contains(point)) {
        selectedPort_ = opening_ ? opening_->name : port_->name();
        firstPort_ = 0;
        refreshPorts();
        selectingPort_ = true;
    } else if (layout_.inputBox.contains(point)) {
        editing_ = true;
    } else if (layout_.sendButton.contains(point)) {
        injectInput();
    } else if (layout_.replyButton.contains(point)) {
        injectReply();
    } else if (layout_.clearButton.contains(point)) {
        clearHistory();
    }
    return layout_.panel.contains(point);
}

void SerialPanel::scroll(sf::Vector2f point, float delta) {
    if (selectingPort_) {
        if (layout_.portList.contains(point)) {
            firstPort_ = moveOffset(firstPort_, lastPage(ports_.size(), visiblePorts), delta);
        }
    } else if (layout_.historyBox.contains(point)) {
        const auto last = lastPage(historyLines(), layout_.visibleLines);
        const auto first = moveOffset(std::min(firstLogLine_.value_or(last), last), last, delta);
        firstLogLine_ = first == last ? std::nullopt : std::optional{first};
    }
}

bool SerialPanel::textEntered(sf::Uint32 character) {
    if (selectingPort_) {
        return true;
    }
    if (!editing_) {
        return false;
    }
    if (character >= 32 && character != 127 && input_.size() < maxInput) {
        input_ += character < 127 ? static_cast<char>(character) : '?';
    }
    return true;
}

bool SerialPanel::keyPressed(sf::Keyboard::Key key) {
    if (selectingPort_) {
        if (key == sf::Keyboard::Escape) {
            selectingPort_ = false;
        }
        return true;
    }
    if (!editing_) {
        return false;
    }
    if (key == sf::Keyboard::BackSpace && !input_.empty()) {
        input_.pop_back();
    } else if (key == sf::Keyboard::Enter) {
        injectInput();
    } else if (key == sf::Keyboard::Escape) {
        blur();
    }
    return true;
}

void SerialPanel::blur() {
    editing_ = false;
    selectingPort_ = false;
}

void SerialPanel::refreshPorts() {
    ports_ = ComPort::enumerate(listError_);
    const auto selected = std::find(ports_.begin(), ports_.end(), selectedPort_);
    if (selected == ports_.end()) {
        selectedPort_.clear();
        firstPort_ = std::min(firstPort_, lastPage(ports_.size(), visiblePorts));
    } else {
        const auto index = static_cast<size_t>(selected - ports_.begin());
        firstPort_ = std::min(index, lastPage(ports_.size(), visiblePorts));
    }
}

void SerialPanel::clickSelector(sf::Vector2f point) {
    if (layout_.refreshButton.contains(point)) {
        refreshPorts();
    } else if (layout_.connectButton.contains(point) && canConnect()) {
        startOpen();
        selectingPort_ = false;
    } else if (layout_.disconnectButton.contains(point) && canDisconnect()) {
        disconnect();
        selectingPort_ = false;
    } else if (layout_.portList.contains(point)) {
        const auto row = static_cast<size_t>((point.y - layout_.portList.top) / portRowHeight);
        const auto index = firstPort_ + row;
        if (index < ports_.size()) {
            selectedPort_ = ports_[index];
        }
    } else if (!layout_.selectorBox.contains(point)) {
        selectingPort_ = false;
    }
}

bool SerialPanel::canConnect() const {
    return port_ && !port_->isOpen() && !selectedPort_.empty();
}

bool SerialPanel::canDisconnect() const {
    return opening_ ? !opening_->canceled : port_->isOpen();
}

void SerialPanel::startOpen(bool automatic) {
    openError_.clear();
    opening_ = std::make_shared<PortOpen>();
    opening_->name = selectedPort_;
    opening_->automatic = automatic;
    auto* worker = new std::shared_ptr<PortOpen>(opening_);
    opening_->port = std::move(port_);
    if (!TrySubmitThreadpoolCallback(PortOpen::run, worker, nullptr)) {
        const auto error = GetLastError();
        delete worker;
        port_ = std::move(opening_->port);
        opening_.reset();
        openError_ = "Cannot start COM open (Win32 " + std::to_string(error) + ')';
    }
}

void SerialPanel::finishOpen() {
    if (!opening_ || !opening_->ready.load(std::memory_order_acquire)) {
        return;
    }
    port_ = std::move(opening_->port);
    if (opening_->canceled || opening_->failed) {
        port_->close();
    }
    if (!opening_->canceled) {
        openError_ = opening_->failed ? "COM initialization failed." : port_->error();
        if (port_->isOpen()) {
            if (opening_->automatic) {
                const auto& bytes = opening_->startupTx;
                if (!bytes.empty() && !port_->enqueueTx(bytes.data(), bytes.size())) {
                    openError_ = port_->error();
                }
            } else if (!saveSerialPort(port_->name())) {
                status_ = "Could not remember the COM port.";
            }
        }
    }
    opening_.reset();
}

void SerialPanel::disconnect() {
    if (opening_) {
        opening_->canceled = true;
    } else {
        port_->close();
        journal_.reset(SerialDirection::ComRx);
        updateHistory();
    }
}

void SerialPanel::pumpCom(size_t capacity) {
    if (port_ && port_->isOpen()) {
        if (!port_->poll(capacity, received_)) {
            openError_ = port_->error();
            journal_.reset(SerialDirection::ComRx);
        } else if (!received_.empty()) {
            const auto count = injectSerial(received_.data(), received_.size());
            journal_.append(SerialDirection::ComRx, received_.data(), count);
        }
    }
}

void SerialPanel::beforeFirmware() {
    finishOpen();
    pumpCom(serialRxCapacity());
    updateHistory();
}

void SerialPanel::afterFirmware() {
    const auto bytes = takeSerialOutput();
    journal_.append(SerialDirection::Tx, bytes.data(), bytes.size());
    if (!bytes.empty()) {
        if (opening_ && opening_->automatic && !opening_->canceled && !opening_->startupOverflow) {
            constexpr size_t startupTxLimit = 64 * 1024;
            auto& pending = opening_->startupTx;
            if (bytes.size() > startupTxLimit - pending.size()) {
                pending.clear();
                opening_->startupOverflow = true;
                status_ = "Startup TX buffer overflow.";
            } else {
                pending.insert(pending.end(), bytes.begin(), bytes.end());
            }
        } else if (port_ && port_->isOpen() && !port_->enqueueTx(bytes.data(), bytes.size())) {
            openError_ = port_->error();
            journal_.reset(SerialDirection::ComRx);
        }
    }
    pumpCom(0);
    journal_.expire();
    updateHistory();
}

void SerialPanel::clearHistory() {
    const auto& entries = journal_.entries();
    hiddenEntries_ = entries.size();
    if (!entries.empty()) {
        hiddenTail_ = reinterpret_cast<uintptr_t>(&entries.back());
        hiddenBytes_ = reinterpret_cast<uintptr_t>(entries.back().bytes.data());
    }
    firstLogLine_.reset();
}

void SerialPanel::updateHistory() {
    // The journal only appends and evicts from the front. Keep the last hidden entry as a
    // view boundary until it is evicted, without touching any stream's pending bytes.
    const auto& entries = journal_.entries();
    while (hiddenEntries_ != 0) {
        const auto& entry = entries[hiddenEntries_ - 1];
        if (reinterpret_cast<uintptr_t>(&entry) == hiddenTail_ &&
            reinterpret_cast<uintptr_t>(entry.bytes.data()) == hiddenBytes_) {
            break;
        }
        --hiddenEntries_;
    }
}

size_t SerialPanel::historyLines() const {
    const auto& entries = journal_.entries();
    size_t lines = 0;
    for (auto it = entries.begin() + hiddenEntries_; it != entries.end(); ++it) {
        lines += lineCount(*it, layout_.logColumns);
    }
    return lines;
}

void SerialPanel::injectInput() {
    std::vector<uint8_t> bytes;
    int high = -1;
    for (char c : input_) {
        if (c == ' ' && high == -1) {
            continue;
        }
        const int digit = hexDigit(c);
        if (digit < 0) {
            high = 0;
            break;
        }
        if (high == -1) {
            high = digit;
        } else {
            bytes.push_back(static_cast<uint8_t>((high << 4) | digit));
            high = -1;
        }
    }
    if (high != -1 || bytes.empty()) {
        status_ = "Enter complete hex bytes.";
    } else if (injectManual(bytes.data(), bytes.size())) {
        status_ = "RX: " + std::to_string(bytes.size()) + " byte(s) queued.";
        input_.clear();
    }
}

void SerialPanel::injectReply() {
    if (injectManual(statusReply.data(), statusReply.size())) {
        status_ = "RX: status reply queued.";
    }
}

bool SerialPanel::injectManual(const uint8_t* bytes, size_t size) {
    if (injectSerial(bytes, size) != size) {
        status_ = "RX queue unavailable or full.";
        return false;
    }
    journal_.append(SerialDirection::ManualRx, bytes, size);
    updateHistory();
    return true;
}

void SerialPanel::drawText(sf::RenderTarget& target,
                           const sf::String& text,
                           sf::Vector2f position,
                           unsigned size,
                           sf::Color color) const {
    sf::Text label(text, font_, size);
    label.setPosition(position);
    label.setFillColor(color);
    target.draw(label);
}

void SerialPanel::drawStatus(sf::RenderTarget& target) const {
    const auto left = layout_.historyBox.left;
    if (opening_) {
        const auto text = opening_->canceled ? L"Local (canceling open...)"
                                             : L"Opening " + opening_->name + L"...";
        drawText(target, text, {left, 58}, 13, accentColor);
    } else if (port_->isOpen()) {
        const auto baud = std::to_wstring(ORCHESTRATOR_SERIAL_BAUD_RATE);
        drawText(target, port_->name() + L"  /  " + baud + L" 8N1", {left, 58}, 13, accentColor);
    } else if (openError_.empty()) {
        drawText(target, "Local", {left, 58}, 13, accentColor);
    } else {
        auto error = fromUtf8("Local: " + openError_);
        const auto limit = error.getSize() > 76 ? 73 : error.getSize();
        auto first = std::min<size_t>(38, limit);
        while (first < limit && first > 0 && error[first] != ' ') {
            --first;
        }
        if (!first) {
            first = std::min<size_t>(38, limit);
        }
        drawText(target, error.substring(0, first), {left, 56}, 12, errorColor);
        if (first < limit) {
            const auto start = first + (error[first] == ' ');
            auto tail = error.substring(start, std::min<size_t>(38, limit - start));
            if (start + tail.getSize() < error.getSize()) {
                tail = tail.substring(0, 35) + "...";
            }
            drawText(target, tail, {left, 70}, 12, errorColor);
        }
    }
}

void SerialPanel::drawHistory(sf::RenderTarget& target) const {
    const auto total = historyLines();
    const auto& box = layout_.historyBox;
    block(target, box, fieldColor);
    const sf::Vector2f origin(box.left + 9, box.top + 6);
    if (!total) {
        drawText(target, "No captured bytes", origin, logFontSize, textColor);
        return;
    }
    const auto visible = layout_.visibleLines;
    const auto columns = layout_.logColumns;
    const auto last = lastPage(total, visible);
    auto skip = std::min(firstLogLine_.value_or(last), last);
    const auto& entries = journal_.entries();
    size_t row = 0;
    for (auto it = entries.begin() + hiddenEntries_; it != entries.end() && row < visible; ++it) {
        const auto count = lineCount(*it, columns);
        if (skip >= count) {
            skip -= count;
            continue;
        }
        const auto color = it->kind == PacketKind::Frame ? textColor : errorColor;
        for (auto line = skip; line < count && row < visible; ++line, ++row) {
            drawText(target,
                     logLine(*it, line, columns),
                     {origin.x, origin.y + logLineHeight * row},
                     logFontSize,
                     color);
        }
        skip = 0;
    }
    if (firstLogLine_) {
        drawText(target, "(history)", {box.left + 93, 91}, 13, textColor);
    }
}

void SerialPanel::drawSelector(sf::RenderTarget& target) const {
    const auto& list = layout_.portList;
    block(target, layout_.selectorBox, buttonColor);
    drawText(target, "COM ports", {list.left, 110}, 13, titleColor);
    if (ports_.size() > visiblePorts) {
        drawText(target, "Mouse wheel to scroll", {list.left + 94, 110}, 12, textColor);
    }
    block(target, list, fieldColor);
    if (!listError_.empty()) {
        drawText(
            target, fromUtf8(listError_).substring(0, 36), {list.left + 6, 134}, 12, errorColor);
    } else if (ports_.empty()) {
        drawText(target, "No COM ports found", {list.left + 6, 134}, 13, textColor);
    }
    for (size_t row = 0; row < visiblePorts && firstPort_ + row < ports_.size(); ++row) {
        const auto& name = ports_[firstPort_ + row];
        const float y = list.top + portRowHeight * row;
        if (name == selectedPort_) {
            block(target, {list.left, y, list.width, portRowHeight}, buttonColor);
        }
        auto label = sf::String(name);
        if (port_ && name == port_->name()) {
            label += " (connected)";
        }
        if (opening_ && name == opening_->name) {
            label += opening_->canceled ? " (canceling)" : " (opening)";
        }
        drawText(target, label, {list.left + 6, y + 3}, 14, titleColor);
    }

    const auto button = [&](const sf::FloatRect& rect, const char* text, bool enabled) {
        block(target, rect, enabled ? fieldColor : sf::Color(32, 46, 61));
        drawText(target, text, {rect.left + 7, rect.top + 4}, 13, enabled ? titleColor : textColor);
    };
    button(layout_.refreshButton, "Refresh", true);
    button(layout_.connectButton, "Connect", canConnect());
    button(layout_.disconnectButton, "Disconnect", canDisconnect());
}

void SerialPanel::draw(sf::RenderTarget& target) const {
    const auto& layout = layout_;
    block(target, layout.panel, sf::Color(23, 31, 43));
    drawText(target, "Serial", {layout.historyBox.left, 32}, 17, titleColor);
    block(target, layout.portButton, buttonColor);
    drawText(target,
             "Port...",
             {layout.portButton.left + 15, layout.portButton.top + 4},
             14,
             titleColor);
    drawStatus(target);
    drawText(target, "Packet log", {layout.historyBox.left, 91}, 13, accentColor);
    block(target, layout.clearButton, buttonColor);
    drawText(
        target, "Clear", {layout.clearButton.left + 8, layout.clearButton.top + 4}, 13, titleColor);
    drawHistory(target);

    drawText(target,
             "Inject local RX (hex)",
             {layout.inputBox.left, layout.inputBox.top - 29},
             14,
             accentColor);
    block(target, layout.inputBox, editing_ ? sf::Color(42, 59, 78) : fieldColor);
    const auto inputColumns = layout.logColumns - 1;
    const auto offset = input_.size() - std::min(input_.size(), inputColumns);
    const auto visible = input_.empty() && !editing_ ? "FF 55 01 00 0B 31" : input_.substr(offset);
    drawText(target,
             visible + (editing_ ? "_" : ""),
             {layout.inputBox.left + 8, layout.inputBox.top + 5},
             logFontSize,
             textColor);
    block(target, layout.sendButton, buttonColor);
    block(target, layout.replyButton, buttonColor);
    drawText(
        target, "Send", {layout.sendButton.left + 15, layout.sendButton.top + 4}, 14, titleColor);
    drawText(target,
             "Reply OK (0B)",
             {layout.replyButton.left + 16, layout.replyButton.top + 4},
             14,
             titleColor);
    drawText(target, status_, {layout.inputBox.left, layout.sendButton.top + 38}, 13, textColor);
    if (selectingPort_) {
        drawSelector(target);
    }
}

} // namespace emulator
