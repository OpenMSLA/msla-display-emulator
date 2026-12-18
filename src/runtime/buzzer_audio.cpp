#include "buzzer_audio.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <mutex>
#include <system_error>
#include <thread>

// clang-format off
#include <windows.h>
#include <mmsystem.h>
// clang-format on

namespace emulator {
namespace {

constexpr unsigned sampleRate = 48000;
constexpr size_t blockSamples = sampleRate * 16 / 1000;
constexpr size_t blockCount = 4;
constexpr double amplitude = 3500;

struct Signal {
    double frequency = 0;
    double duty = 0;
    uint32_t durationMs = 0;
};

struct AudioBlock {
    std::array<int16_t, blockSamples> samples{};
    WAVEHDR header{};
    double frequency = 0;
    DWORD sampleCount = 0;
};

using AudioQueue = std::array<AudioBlock, blockCount>;

class PlaybackQueue {
public:
    explicit PlaybackQueue(AudioQueue& blocks) :
        blocks_(blocks) {}

    AudioBlock* nextBlock() {
        return queued_ < blocks_.size() ? &blocks_[(head_ + queued_) % blocks_.size()] : nullptr;
    }

    void submitted(AudioBlock& block, double frequency, DWORD sampleCount) {
        block.frequency = frequency;
        block.sampleCount = sampleCount;
        if (!queued_) {
            changeFrequency(frequency);
        }
        ++queued_;
    }

    void collectCompleted() {
        while (queued_ && (blocks_[head_].header.dwFlags & WHDR_DONE)) {
            const auto count = blocks_[head_].sampleCount;
            playedSamples_ += count;
            completedSamples_ += count;
            --queued_;
            head_ = (head_ + 1) % blocks_.size();
            changeFrequency(queued_ ? blocks_[head_].frequency : 0);
        }
    }

    void finish(HWAVEOUT device) {
        MMTIME position{};
        position.wType = TIME_SAMPLES;
        const bool havePosition =
            queued_ &&
            waveOutGetPosition(device, &position, sizeof(position)) == MMSYSERR_NOERROR &&
            position.wType == TIME_SAMPLES;
        collectCompleted();
        if (queued_ && havePosition) {
            DWORD uncollectedSamples = position.u.sample - completedSamples_;
            DWORD pendingSamples = 0;
            for (size_t i = 0; i < queued_; ++i) {
                pendingSamples += blocks_[(head_ + i) % blocks_.size()].sampleCount;
            }
            if (uncollectedSamples <= pendingSamples) {
                for (size_t i = 0; i < queued_ && uncollectedSamples; ++i) {
                    const auto& block = blocks_[(head_ + i) % blocks_.size()];
                    const auto played = std::min(uncollectedSamples, block.sampleCount);
                    changeFrequency(block.frequency);
                    playedSamples_ += played;
                    uncollectedSamples -= played;
                }
            }
        }
        changeFrequency(0);
        queued_ = 0;
        completedSamples_ = 0;
    }

    const BuzzerPlaybackInfo& info() const {
        return info_;
    }

private:
    void changeFrequency(double frequency) {
        if (frequency == info_.currentFrequency) {
            return;
        }
        if (playedSamples_) {
            info_.lastFrequency = info_.currentFrequency;
            info_.lastDurationMs = playedSamples_ / (sampleRate / 1000);
        }
        info_.currentFrequency = frequency;
        playedSamples_ = 0;
    }

    AudioQueue& blocks_;
    size_t head_ = 0;
    size_t queued_ = 0;
    DWORD completedSamples_ = 0;
    uint64_t playedSamples_ = 0;
    BuzzerPlaybackInfo info_;
};

class BuzzerAudio {
public:
    ~BuzzerAudio() {
        if (!event_) {
            return;
        }
        {
            std::lock_guard lock(mutex_);
            closing_ = true;
        }
        SetEvent(event_);
        if (worker_.joinable()) {
            worker_.join();
        }
        CloseHandle(event_);
    }

    void set(Signal next) {
        std::lock_guard lock(mutex_);
        if (!event_) {
            if (!next.frequency) {
                return;
            }
            event_ = CreateEventW(nullptr, FALSE, FALSE, nullptr);
            if (!event_) {
                return;
            }
            try {
                worker_ = std::thread(&BuzzerAudio::play, this);
            } catch (const std::system_error&) {
                CloseHandle(event_);
                event_ = nullptr;
                return;
            }
        }
        signal_ = next;
        changed_ = true;
        SetEvent(event_);
    }

    BuzzerPlaybackInfo playbackInfo() {
        std::lock_guard lock(mutex_);
        return playbackInfo_;
    }

private:
    void publish(const BuzzerPlaybackInfo& info) {
        std::lock_guard lock(mutex_);
        playbackInfo_ = info;
    }

    void play() {
        WAVEFORMATEX format{};
        format.wFormatTag = WAVE_FORMAT_PCM;
        format.nChannels = 1;
        format.nSamplesPerSec = sampleRate;
        format.wBitsPerSample = 16;
        format.nBlockAlign = sizeof(int16_t);
        format.nAvgBytesPerSec = format.nSamplesPerSec * format.nBlockAlign;

        HWAVEOUT device = nullptr;
        if (waveOutOpen(&device,
                        WAVE_MAPPER,
                        &format,
                        reinterpret_cast<DWORD_PTR>(event_),
                        0,
                        CALLBACK_EVENT) != MMSYSERR_NOERROR) {
            return;
        }
        AudioQueue blocks;
        size_t prepared = 0;
        for (auto& block : blocks) {
            block.header.lpData = reinterpret_cast<char*>(block.samples.data());
            block.header.dwBufferLength = sizeof(block.samples);
            if (waveOutPrepareHeader(device, &block.header, sizeof(WAVEHDR)) != MMSYSERR_NOERROR) {
                break;
            }
            ++prepared;
        }
        if (prepared == blocks.size()) {
            PlaybackQueue queue(blocks);
            stream(device, queue);
            queue.finish(device);
            publish(queue.info());
        }
        waveOutReset(device);
        for (size_t i = 0; i < prepared; ++i) {
            waveOutUnprepareHeader(device, &blocks[i].header, sizeof(WAVEHDR));
        }
        waveOutClose(device);
    }

    void stream(HWAVEOUT device, PlaybackQueue& queue) {
        Signal current;
        uint64_t remaining = 0;
        double phase = 0;
        for (;;) {
            bool stop = false;
            {
                std::lock_guard lock(mutex_);
                if (closing_) {
                    return;
                }
                if (changed_) {
                    stop = current.frequency && !signal_.frequency;
                    current = signal_;
                    remaining = uint64_t(current.durationMs) * sampleRate / 1000;
                    changed_ = false;
                }
            }
            if (stop) {
                queue.finish(device);
                const auto result = waveOutReset(device);
                publish(queue.info());
                if (result != MMSYSERR_NOERROR) {
                    return;
                }
                phase = 0;
            }
            queue.collectCompleted();
            for (size_t i = 0; i < blockCount && current.frequency; ++i) {
                auto* block = queue.nextBlock();
                if (!block) {
                    break;
                }
                const auto count =
                    current.durationMs ? std::min<uint64_t>(remaining, blockSamples) : blockSamples;
                if (!count) {
                    break;
                }
                const double step = current.frequency / sampleRate;
                for (size_t j = 0; j < count; ++j) {
                    const double pulse = phase < current.duty ? 1.0 : 0.0;
                    block->samples[j] = static_cast<int16_t>((pulse - current.duty) * amplitude);
                    phase += step;
                    phase -= std::floor(phase);
                }
                block->header.dwBufferLength = static_cast<DWORD>(count * sizeof(int16_t));
                if (waveOutWrite(device, &block->header, sizeof(WAVEHDR)) != MMSYSERR_NOERROR) {
                    return;
                }
                queue.submitted(*block, current.frequency, static_cast<DWORD>(count));
                queue.collectCompleted();
                if (current.durationMs) {
                    remaining -= count;
                }
            }
            publish(queue.info());
            if (WaitForSingleObject(event_, INFINITE) != WAIT_OBJECT_0) {
                return;
            }
        }
    }

    HANDLE event_ = nullptr;
    std::mutex mutex_;
    std::thread worker_;
    Signal signal_;
    BuzzerPlaybackInfo playbackInfo_;
    bool changed_ = false;
    bool closing_ = false;
};

BuzzerAudio& buzzerAudio() {
    static BuzzerAudio audio;
    return audio;
}

} // namespace

void setBuzzerTone(double frequency, double duty, uint32_t durationMs) {
    if (!(frequency > 0 && frequency < sampleRate / 2 && duty > 0 && duty < 1)) {
        frequency = 0;
    }
    buzzerAudio().set({frequency, duty, durationMs});
}

BuzzerPlaybackInfo buzzerPlaybackInfo() {
    return buzzerAudio().playbackInfo();
}

} // namespace emulator
