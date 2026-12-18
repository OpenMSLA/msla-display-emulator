#pragma once

#include <Arduino.h>
#include <memory>

namespace fs {

enum SeekMode { SeekSet, SeekCur, SeekEnd };

class File {
public:
    explicit operator bool() const;
    size_t read(uint8_t* buffer, size_t count);
    int read();
    bool seek(uint32_t position, SeekMode mode = SeekSet);
    size_t size() const;
    size_t position() const;
    void close();

private:
    struct State;
    std::shared_ptr<State> state_;
    friend class LittleFSFS;
};

class LittleFSFS {
public:
    bool begin(bool formatOnFail = false,
               const char* basePath = "/littlefs",
               uint8_t maxOpenFiles = 10,
               const char* partitionLabel = "spiffs");
    File open(const char* path, const char* mode = "r", bool create = false);

    File open(const String& path, const char* mode = "r", bool create = false) {
        return open(path.c_str(), mode, create);
    }
};

} // namespace fs

using fs::File;
