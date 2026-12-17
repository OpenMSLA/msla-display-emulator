#pragma once

#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <vector>

namespace emulator {

enum class SerialDirection { Tx, ComRx, ManualRx };
enum class PacketKind { Frame, BadCrc, Raw, Incomplete };

struct PacketJournalEntry {
    SerialDirection direction;
    PacketKind kind;
    std::vector<uint8_t> bytes;
};

class PacketJournal {
public:
    using Clock = std::chrono::steady_clock;

    void append(SerialDirection direction, const uint8_t* data, size_t size);
    void append(SerialDirection direction, const uint8_t* data, size_t size, Clock::time_point now);
    void expire();
    void expire(Clock::time_point now);
    void clear();
    void reset(SerialDirection direction);
    const std::deque<PacketJournalEntry>& entries() const;

private:
    struct Stream {
        std::vector<uint8_t> pending;
        Clock::time_point lastByte{};
    };

    Stream& stream(SerialDirection direction);
    void parse(SerialDirection direction, bool flush);
    void recoverIncomplete(SerialDirection direction, const uint8_t* data, size_t size);
    void addEntry(SerialDirection direction, PacketKind kind, const uint8_t* data, size_t size);

    std::array<Stream, 3> streams_;
    std::deque<PacketJournalEntry> entries_;
};

} // namespace emulator
