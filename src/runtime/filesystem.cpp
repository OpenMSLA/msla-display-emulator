#include "host.h"

#include <LittleFS.h>
#include <fstream>
#include <string_view>

namespace {
std::filesystem::path configuredRoot;
std::filesystem::path mountedRoot;
} // namespace

fs::LittleFSFS LittleFS;

void emulator::setDataRoot(std::filesystem::path root) {
    configuredRoot = std::move(root);
    mountedRoot.clear();
}

struct fs::File::State {
    std::ifstream stream;
    size_t size = 0;
    size_t position = 0;
};

bool fs::LittleFSFS::begin(bool, const char*, uint8_t, const char*) {
    std::error_code error;
    mountedRoot.clear();
    if (configuredRoot.empty() || !std::filesystem::is_directory(configuredRoot, error)) {
        return false;
    }
    auto root = std::filesystem::canonical(configuredRoot, error);
    if (error) {
        return false;
    }
    mountedRoot = std::move(root);
    return true;
}

fs::File fs::LittleFSFS::open(const char* path, const char* mode, bool) {
    if (mountedRoot.empty() || !path || path[0] != '/' || !mode || std::string_view(mode) != "r") {
        return {};
    }
    std::string_view name(path + 1);
    if (name.empty() || name.find_first_of("\\:") != std::string_view::npos) {
        return {};
    }
    auto relative = std::filesystem::u8path(name);
    if (relative.has_root_path()) {
        return {};
    }
    for (const auto& part : relative) {
        if (part == "..") {
            return {};
        }
    }
    std::error_code error;
    auto filePath = std::filesystem::canonical(mountedRoot / relative, error);
    if (error) {
        return {};
    }
    const auto within = filePath.lexically_relative(mountedRoot);
    if (within.empty() || *within.begin() == ".." ||
        !std::filesystem::is_regular_file(filePath, error)) {
        return {};
    }
    const auto size = std::filesystem::file_size(filePath, error);
    if (error || size > SIZE_MAX) {
        return {};
    }
    File file;
    file.state_ = std::make_shared<File::State>();
    file.state_->stream.open(filePath, std::ios::binary);
    if (!file) {
        return {};
    }
    file.state_->size = static_cast<size_t>(size);
    return file;
}

fs::File::operator bool() const {
    return state_ && state_->stream.is_open();
}

size_t fs::File::read(uint8_t* buffer, size_t count) {
    if (!*this || !count) {
        return 0;
    }
    count = std::min(count, state_->size - state_->position);
    state_->stream.read(reinterpret_cast<char*>(buffer), static_cast<std::streamsize>(count));
    const auto read = static_cast<size_t>(state_->stream.gcount());
    state_->position += read;
    return read;
}

int fs::File::read() {
    uint8_t value;
    return read(&value, 1) == 1 ? value : -1;
}

bool fs::File::seek(uint32_t position, SeekMode mode) {
    if (!*this) {
        return false;
    }
    uint64_t target = position;
    if (mode == SeekCur) {
        target += state_->position;
    } else if (mode == SeekEnd) {
        if (position > state_->size) {
            return false;
        }
        target = state_->size - position;
    }
    if (target > state_->size) {
        return false;
    }
    state_->stream.clear();
    if (!state_->stream.seekg(static_cast<std::streamoff>(target), std::ios::beg)) {
        return false;
    }
    state_->position = static_cast<size_t>(target);
    return true;
}

size_t fs::File::size() const {
    return *this ? state_->size : 0;
}

size_t fs::File::position() const {
    return *this ? state_->position : 0;
}

void fs::File::close() {
    if (*this) {
        state_->stream.close();
    }
    state_.reset();
}
