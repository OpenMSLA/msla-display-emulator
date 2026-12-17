# COM bridge and packet log

The Windows emulator can use one endpoint of a com0com pair for two-way traffic with an external application while keeping the firmware source untouched. Start in Local mode; `Port...` shows detected endpoints and lets the user explicitly connect or disconnect at 115200 baud, 8N1, without flow control. Do not select or open a port automatically. Failed opens or link errors are visible in the panel; Local operation remains available.

Manual hex and `Reply OK (0B)` still feed the emulated firmware’s RX, including when a COM port is open. They do not write to COM. Distinguish manual RX from COM RX in the journal. TX means bytes emitted by the firmware; RX means bytes delivered to the firmware. The journal must not modify the transported stream.

Frame the journal per direction using `FF 55`, the two-byte little-endian payload length and CRC8. A marker within a payload is not a new packet. Keep partial frames across polls. Begin each complete frame on a fresh line with RX/TX; indent wrapped lines. Preserve malformed and unframed bytes as diagnostics and allow inspection of recent entries.

Use a separate Win32 transport, rather than a second serial-library dependency or changes to Arduino/firmware parsing. A selector in the existing SFML window keeps display and connection state together; the port dialog is not a separate application. Existing source layout under `src/` and byte-identical copied firmware under `emulated/` remain unchanged.
