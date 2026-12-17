#pragma once

#include <string>
#include <string_view>

namespace emulator {

std::wstring loadSerialPort();
bool saveSerialPort(std::wstring_view port);

} // namespace emulator
