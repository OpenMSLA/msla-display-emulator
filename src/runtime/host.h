#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <vector>

namespace emulator {

void setDataRoot(std::filesystem::path root);
uint8_t backlight();
size_t serialRxCapacity();
size_t injectSerial(const uint8_t* bytes, size_t size);
std::vector<uint8_t> takeSerialOutput();
void setTouch(uint16_t x, uint16_t y, bool pressed);
void cancelTouch();

} // namespace emulator
