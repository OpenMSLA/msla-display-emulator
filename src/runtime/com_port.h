#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace emulator {

class ComPort {
public:
    ComPort();
    ~ComPort();
    ComPort(const ComPort&) = delete;
    ComPort& operator=(const ComPort&) = delete;

    static std::vector<std::wstring> enumerate(std::string& error);
    bool open(std::wstring_view name, uint32_t baud);
    // Disconnects immediately. If open reports cleanup is pending, retry shortly.
    void close();
    bool isOpen() const;
    const std::wstring& name() const;
    const std::string& error() const;
    size_t pendingTxBytes() const;

    // Copies the entire batch into the TX queue; overflow closes the connection.
    bool enqueueTx(const uint8_t* bytes, size_t size);
    // Replaces received with up to rxCapacity bytes. False means disconnected.
    bool poll(size_t rxCapacity, std::vector<uint8_t>& received);

private:
    struct State;
    std::unique_ptr<State> state_;

    bool fail(std::string error);
    bool pumpTx();
    bool pumpRx(size_t capacity, std::vector<uint8_t>& received);
};

} // namespace emulator
