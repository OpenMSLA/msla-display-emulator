#include "com_port.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cstring>
#include <utility>
#include <windows.h>

namespace emulator {
namespace {

constexpr size_t chunkSize = 4096;
constexpr size_t txLimit = 64 * 1024;

std::string windowsError(std::string operation, DWORD code) {
    std::array<wchar_t, 512> message{};
    DWORD length = FormatMessageW(FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS,
                                  nullptr,
                                  code,
                                  0,
                                  message.data(),
                                  message.size(),
                                  nullptr);
    while (length && (message[length - 1] == L'\r' || message[length - 1] == L'\n' ||
                      message[length - 1] == L' ')) {
        --length;
    }
    operation += " (Win32 " + std::to_string(code) + ')';
    if (length) {
        std::array<char, 2048> utf8{};
        const int chars = WideCharToMultiByte(
            CP_UTF8, 0, message.data(), length, utf8.data(), utf8.size(), nullptr, nullptr);
        if (chars) {
            operation.append(": ").append(utf8.data(), chars);
        }
    }
    return operation;
}

bool isPortName(std::wstring_view name) {
    return name.size() > 3 && (name[0] == L'C' || name[0] == L'c') &&
           (name[1] == L'O' || name[1] == L'o') && (name[2] == L'M' || name[2] == L'm') &&
           name[3] >= L'1' && name[3] <= L'9' &&
           std::all_of(
               name.begin() + 4, name.end(), [](wchar_t c) { return c >= L'0' && c <= L'9'; });
}

struct Operation {
    OVERLAPPED overlapped{};
    DWORD size = 0;
    bool pending = false;

    bool prepare(DWORD bytes) {
        const HANDLE event = overlapped.hEvent;
        overlapped = {};
        overlapped.hEvent = event;
        size = bytes;
        return ResetEvent(event);
    }

    DWORD complete(HANDLE port, DWORD& transferred) {
        if (GetOverlappedResult(port, &overlapped, &transferred, FALSE)) {
            pending = false;
            return ERROR_SUCCESS;
        }
        const DWORD code = GetLastError();
        pending = code == ERROR_IO_INCOMPLETE;
        return code;
    }

    void cancel(HANDLE port) {
        if (pending) {
            CancelIoEx(port, &overlapped);
        }
    }

    void release(HANDLE port) {
        if (pending) {
            DWORD ignored;
            GetOverlappedResult(port, &overlapped, &ignored, TRUE);
        }
        if (overlapped.hEvent) {
            CloseHandle(overlapped.hEvent);
        }
        *this = {};
    }
};

} // namespace

struct ComPort::State {
    struct Session {
        HANDLE port = INVALID_HANDLE_VALUE;
        PTP_WORK cleanup = nullptr;
        std::shared_ptr<std::atomic_bool> retired = std::make_shared<std::atomic_bool>(false);
        Operation read;
        Operation write;
        std::array<uint8_t, chunkSize> rx;
        size_t rxStart = 0;
        size_t rxEnd = 0;
        std::array<uint8_t, txLimit> tx;
        size_t txStart = 0;
        size_t txSize = 0;

        ~Session() {
            if (cleanup) {
                CloseThreadpoolWork(cleanup);
            }
        }

        static void CALLBACK retire(PTP_CALLBACK_INSTANCE instance, void* context, PTP_WORK) {
            std::unique_ptr<Session> session(static_cast<Session*>(context));
            CallbackMayRunLong(instance);
            const HANDLE port = session->port;
            session->read.cancel(port);
            session->write.cancel(port);
            if (session->read.pending || session->write.pending) {
                PurgeComm(port, PURGE_RXABORT | PURGE_TXABORT);
            }
            session->read.release(port);
            session->write.release(port);
            PurgeComm(port, PURGE_RXCLEAR | PURGE_TXCLEAR);
            CloseHandle(port);
            session->retired->store(true, std::memory_order_release);
        }
    };

    std::unique_ptr<Session> session;
    std::shared_ptr<std::atomic_bool> retiring;
    std::wstring name;
    std::string error;
};

ComPort::ComPort() :
    state_(std::make_unique<State>()) {}

ComPort::~ComPort() {
    close();
}

std::vector<std::wstring> ComPort::enumerate(std::string& error) {
    error.clear();
    std::vector<wchar_t> buffer(4096);
    while (!QueryDosDeviceW(nullptr, buffer.data(), static_cast<DWORD>(buffer.size()))) {
        const DWORD code = GetLastError();
        if (code != ERROR_INSUFFICIENT_BUFFER || buffer.size() >= 1024 * 1024) {
            error = windowsError("Cannot enumerate COM ports", code);
            return {};
        }
        buffer.resize(buffer.size() * 2);
    }
    std::vector<std::wstring> ports;
    for (auto entry = buffer.data(); *entry;) {
        const std::wstring_view name(entry);
        if (isPortName(name)) {
            ports.emplace_back(std::wstring(L"COM") + std::wstring(name.substr(3)));
        }
        entry += name.size() + 1;
    }
    std::sort(ports.begin(), ports.end(), [](const auto& a, const auto& b) {
        return a.size() == b.size() ? a < b : a.size() < b.size();
    });
    ports.erase(std::unique(ports.begin(), ports.end()), ports.end());
    return ports;
}

bool ComPort::open(std::wstring_view name, uint32_t baud) {
    const std::wstring requestedName(name);
    close();
    state_->error.clear();
    if (!isPortName(requestedName) || !baud) {
        return fail("A COM port name and a nonzero baud rate are required.");
    }
    if (state_->retiring && !state_->retiring->load(std::memory_order_acquire)) {
        return fail("The previous COM connection is still closing; retry shortly.");
    }
    state_->retiring.reset();

    std::wstring portName = L"COM" + requestedName.substr(3);
    const std::wstring path = L"\\\\.\\" + portName;
    auto session = std::make_unique<State::Session>();
    session->cleanup = CreateThreadpoolWork(State::Session::retire, session.get(), nullptr);
    if (!session->cleanup) {
        return fail(windowsError("CreateThreadpoolWork", GetLastError()));
    }
    const HANDLE port = CreateFileW(path.c_str(),
                                    GENERIC_READ | GENERIC_WRITE,
                                    0,
                                    nullptr,
                                    OPEN_EXISTING,
                                    FILE_FLAG_OVERLAPPED,
                                    nullptr);
    if (port == INVALID_HANDLE_VALUE) {
        const DWORD code = GetLastError();
        return fail(
            windowsError("Cannot open " + std::string(portName.begin(), portName.end()), code));
    }
    session->port = port;
    state_->session = std::move(session);

    DCB config{};
    config.DCBlength = sizeof(config);
    if (!GetCommState(port, &config)) {
        return fail(windowsError("GetCommState", GetLastError()));
    }
    config.BaudRate = baud;
    config.fBinary = TRUE;
    config.fParity = FALSE;
    config.fOutxCtsFlow = FALSE;
    config.fOutxDsrFlow = FALSE;
    config.fDtrControl = DTR_CONTROL_ENABLE;
    config.fDsrSensitivity = FALSE;
    config.fTXContinueOnXoff = TRUE;
    config.fOutX = FALSE;
    config.fInX = FALSE;
    config.fErrorChar = FALSE;
    config.fNull = FALSE;
    config.fRtsControl = RTS_CONTROL_ENABLE;
    config.fAbortOnError = FALSE;
    config.ByteSize = 8;
    config.Parity = NOPARITY;
    config.StopBits = ONESTOPBIT;
    if (!SetCommState(port, &config)) {
        return fail(windowsError("SetCommState", GetLastError()));
    }

    COMMTIMEOUTS timeouts{};
    timeouts.ReadIntervalTimeout = MAXDWORD;
    if (!SetCommTimeouts(port, &timeouts)) {
        return fail(windowsError("SetCommTimeouts", GetLastError()));
    }
    if (!PurgeComm(port, PURGE_RXCLEAR | PURGE_TXCLEAR)) {
        return fail(windowsError("PurgeComm", GetLastError()));
    }
    auto& s = *state_->session;
    for (auto* operation : {&s.read, &s.write}) {
        operation->overlapped.hEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
        if (!operation->overlapped.hEvent) {
            return fail(windowsError("CreateEventW", GetLastError()));
        }
    }
    state_->name = std::move(portName);
    return true;
}

void ComPort::close() {
    auto& s = *state_;
    if (s.session) {
        s.name.clear();
        s.retiring = s.session->retired;
        const PTP_WORK cleanup = s.session.release()->cleanup;
        SubmitThreadpoolWork(cleanup);
    }
}

bool ComPort::isOpen() const {
    return static_cast<bool>(state_->session);
}

const std::wstring& ComPort::name() const {
    return state_->name;
}

const std::string& ComPort::error() const {
    return state_->error;
}

size_t ComPort::pendingTxBytes() const {
    return isOpen() ? state_->session->txSize : 0;
}

bool ComPort::enqueueTx(const uint8_t* bytes, size_t size) {
    if (!isOpen()) {
        return false;
    }
    auto& s = *state_->session;
    if (size > s.tx.size() - s.txSize) {
        return fail("COM transmit queue overflow; connection closed.");
    }
    if (size) {
        const size_t tail = (s.txStart + s.txSize) % s.tx.size();
        const size_t first = std::min(size, s.tx.size() - tail);
        std::memcpy(s.tx.data() + tail, bytes, first);
        std::memcpy(s.tx.data(), bytes + first, size - first);
        s.txSize += size;
    }
    return true;
}

bool ComPort::poll(size_t rxCapacity, std::vector<uint8_t>& received) {
    received.clear();
    if (!isOpen()) {
        return false;
    }
    DWORD flags = 0;
    if (!ClearCommError(state_->session->port, &flags, nullptr)) {
        return fail(windowsError("ClearCommError", GetLastError()));
    }
    if (flags & (CE_OVERRUN | CE_RXOVER)) {
        return fail("COM receive buffer overrun; connection closed.");
    }
    if (flags & (CE_FRAME | CE_RXPARITY | CE_BREAK | CE_IOE | CE_TXFULL)) {
        return fail("COM line error (flags " + std::to_string(flags) + "); connection closed.");
    }
    return pumpTx() && pumpRx(rxCapacity, received);
}

bool ComPort::fail(std::string error) {
    state_->error = std::move(error);
    close();
    return false;
}

bool ComPort::pumpTx() {
    auto& s = *state_->session;
    auto& op = s.write;
    if (!op.pending) {
        if (!s.txSize) {
            return true;
        }
        const auto size =
            static_cast<DWORD>(std::min({s.txSize, s.tx.size() - s.txStart, chunkSize}));
        if (!op.prepare(size)) {
            return fail(windowsError("ResetEvent (TX)", GetLastError()));
        }
        if (!WriteFile(s.port, s.tx.data() + s.txStart, size, nullptr, &op.overlapped)) {
            const DWORD code = GetLastError();
            if (code == ERROR_IO_PENDING) {
                op.pending = true;
                return true;
            }
            return fail(windowsError("WriteFile", code));
        }
    }

    DWORD count = 0;
    const DWORD code = op.complete(s.port, count);
    if (code == ERROR_IO_INCOMPLETE) {
        return true;
    }
    if (code != ERROR_SUCCESS) {
        return fail(windowsError("WriteFile completion", code));
    }
    if (!count || count > op.size) {
        return fail("COM write returned an invalid byte count; connection closed.");
    }
    s.txStart = (s.txStart + count) % s.tx.size();
    s.txSize -= count;
    return true;
}

bool ComPort::pumpRx(size_t capacity, std::vector<uint8_t>& received) {
    auto& s = *state_->session;
    auto& op = s.read;
    if (s.rxStart == s.rxEnd) {
        if (!op.pending) {
            if (!capacity) {
                return true;
            }
            const auto size = static_cast<DWORD>(std::min(capacity, s.rx.size()));
            if (!op.prepare(size)) {
                return fail(windowsError("ResetEvent (RX)", GetLastError()));
            }
            if (!ReadFile(s.port, s.rx.data(), size, nullptr, &op.overlapped)) {
                const DWORD code = GetLastError();
                if (code == ERROR_IO_PENDING) {
                    op.pending = true;
                    return true;
                }
                return fail(windowsError("ReadFile", code));
            }
        }
        DWORD count = 0;
        const DWORD code = op.complete(s.port, count);
        if (code == ERROR_IO_INCOMPLETE) {
            return true;
        }
        if (code != ERROR_SUCCESS) {
            return fail(windowsError("ReadFile completion", code));
        }
        if (count > op.size) {
            return fail("COM read returned an invalid byte count; connection closed.");
        }
        s.rxStart = 0;
        s.rxEnd = count;
    }

    const auto count = std::min(capacity, s.rxEnd - s.rxStart);
    received.assign(s.rx.data() + s.rxStart, s.rx.data() + s.rxStart + count);
    s.rxStart += count;
    return true;
}

} // namespace emulator
