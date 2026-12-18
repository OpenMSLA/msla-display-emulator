#include "packet_journal.h"

#include <algorithm>
#include <limits>

namespace emulator {
namespace {

constexpr uint8_t syncFirst = 0xff;
constexpr uint8_t syncSecond = 0x55;
constexpr size_t syncSize = 2;
constexpr size_t headerSize = 4;
constexpr size_t minFrameSize = headerSize + 1;
constexpr size_t maxFrameSize = minFrameSize + std::numeric_limits<uint16_t>::max();
constexpr size_t maxRawSize = 256;
constexpr size_t maxEntries = 256;
constexpr auto idleTimeout = std::chrono::milliseconds(500);

constexpr std::array<uint8_t, 256> makeCrcTable() {
    std::array<uint8_t, 256> table{};
    for (size_t i = 0; i < table.size(); ++i) {
        auto crc = static_cast<uint8_t>(i);
        for (int bit = 0; bit < 8; ++bit) {
            crc = static_cast<uint8_t>((crc << 1) ^ ((crc & 0x80) ? 0x07 : 0));
        }
        table[i] = crc;
    }
    return table;
}

uint8_t payloadCrc(const uint8_t* first, const uint8_t* last) {
    constexpr auto table = makeCrcTable();
    uint8_t crc = 0;
    while (first != last) {
        crc = table[crc ^ *first++];
    }
    return crc;
}

size_t declaredFrameSize(const uint8_t* data) {
    return minFrameSize + (data[syncSize] | (size_t{data[syncSize + 1]} << 8));
}

bool validCrc(const uint8_t* data, size_t frameSize) {
    const auto* crc = data + frameSize - 1;
    return payloadCrc(data + headerSize, crc) == *crc;
}

} // namespace

void PacketJournal::append(SerialDirection direction, const uint8_t* data, size_t size) {
    append(direction, data, size, Clock::now());
}

void PacketJournal::append(SerialDirection direction,
                           const uint8_t* data,
                           size_t size,
                           Clock::time_point now) {
    if (size == 0) {
        return;
    }
    expire(now);
    auto& input = stream(direction);
    input.lastByte = now;
    while (size != 0) {
        const auto count = std::min(size, maxFrameSize - input.pending.size());
        input.pending.insert(input.pending.end(), data, data + count);
        parse(direction, false);
        data += count;
        size -= count;
    }
}

void PacketJournal::expire() {
    expire(Clock::now());
}

void PacketJournal::expire(Clock::time_point now) {
    std::array directions{SerialDirection::Tx, SerialDirection::ComRx, SerialDirection::ManualRx};
    std::sort(directions.begin(), directions.end(), [this](auto left, auto right) {
        const auto lhs = stream(left).lastByte;
        const auto rhs = stream(right).lastByte;
        return lhs == rhs ? left < right : lhs < rhs;
    });
    for (auto direction : directions) {
        const auto& input = stream(direction);
        if (!input.pending.empty() && now - input.lastByte >= idleTimeout) {
            reset(direction);
        }
    }
}

void PacketJournal::clear() {
    entries_.clear();
    for (auto& input : streams_) {
        input.pending.clear();
    }
}

void PacketJournal::reset(SerialDirection direction) {
    parse(direction, true);
}

const std::deque<PacketJournalEntry>& PacketJournal::entries() const {
    return entries_;
}

PacketJournal::Stream& PacketJournal::stream(SerialDirection direction) {
    return streams_[static_cast<size_t>(direction)];
}

void PacketJournal::parse(SerialDirection direction, bool flush) {
    auto& input = stream(direction);
    const auto* data = input.pending.data();
    const auto size = input.pending.size();
    size_t pos = 0;
    while (pos < size) {
        auto sync = pos;
        while (sync < size &&
               (data[sync] != syncFirst || (sync + 1 < size && data[sync + 1] != syncSecond))) {
            ++sync;
        }
        while (pos < sync) {
            const auto count = std::min(maxRawSize, sync - pos);
            addEntry(direction, PacketKind::Raw, data + pos, count);
            pos += count;
        }
        if (pos == size) {
            break;
        }

        const auto available = size - pos;
        const auto frameSize =
            available < headerSize ? minFrameSize : declaredFrameSize(data + pos);
        if (available < frameSize) {
            if (!flush) {
                break;
            }
            addEntry(direction, PacketKind::Incomplete, data + pos, available);
            recoverIncomplete(direction, data + pos, available);
            pos = size;
            break;
        }
        const auto kind = validCrc(data + pos, frameSize) ? PacketKind::Frame : PacketKind::BadCrc;
        addEntry(direction, kind, data + pos, frameSize);
        // A complete candidate owns its declared span even on bad CRC. Rescanning it could
        // consume an adjacent frame or make framing depend on how the input was split.
        pos += frameSize;
    }
    input.pending.erase(input.pending.begin(), input.pending.begin() + pos);
}

void PacketJournal::recoverIncomplete(SerialDirection direction, const uint8_t* data, size_t size) {
    // An incomplete candidate has no established end. On flush, spend at most one extra
    // pending-buffer length on CRC checks and copies to recover complete frames within it.
    auto budget = size;
    for (size_t pos = 1; size - pos >= minFrameSize && budget >= minFrameSize; ++pos) {
        if (data[pos] != syncFirst || data[pos + 1] != syncSecond) {
            continue;
        }
        const auto frameSize = declaredFrameSize(data + pos);
        if (frameSize > size - pos || frameSize > budget) {
            continue;
        }
        budget -= frameSize;
        if (validCrc(data + pos, frameSize)) {
            addEntry(direction, PacketKind::Frame, data + pos, frameSize);
            pos += frameSize - 1;
        }
    }
}

void PacketJournal::addEntry(SerialDirection direction,
                             PacketKind kind,
                             const uint8_t* data,
                             size_t size) {
    entries_.push_back({direction, kind, {data, data + size}});
    if (entries_.size() > maxEntries) {
        entries_.pop_front();
    }
}

} // namespace emulator
