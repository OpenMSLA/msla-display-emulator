# OpenMSLA Display Emulator

An SFML-based Windows emulator for ESP32 display interfaces. The firmware sources compile alongside the emulator without modification, and the emulator calls `setup()` and `loop()`.

> [!WARNING]
> The emulator code was written by AI. The developer does not guarantee 100% coverage of usage scenarios or exact behavior matching the real hardware.

<p align="center">
  <img src="res/screenshot.png" alt="Emulator screenshot" width="720">
</p>

## Build and run

You need Windows x64, CMake 3.24+, MinGW-w64 GCC (`g++` and `mingw32-make` on your `PATH`), and Git to download SFML 2.6.2 on the first build. The build was tested with GCC 13.2.

The firmware is not tracked in Git. Before building, copy the `src/`, `include/`, and `data/` directories from your PlatformIO project into `emulated/`, preserving their structure and contents. You do not need to add `main()` or any special macros to the firmware.

From the repository root:

```powershell
cmake -S . -B build -G "MinGW Makefiles" -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel
.\build\msla-display-emulator.exe
```

The build copies the firmware assets to `build/data/`. Keep the `data/` directory next to the `.exe`. You do not need to install MinGW or SFML to run the emulator. If you delete or rename assets in `emulated/data/`, build into a new directory (for example, `-B build-fresh`): a regular rebuild does not remove old copies.

## Display and serial

- The firmware display is on the left. The left mouse button acts as a touch input. Use **−** and **+** above the preview to change its scale without resizing the rest of the interface. Maximize the window for more room to zoom in.
- Above the display, the debug readout shows window FPS, average firmware `loop()` time, and cumulative serial TX/RX bytes. RX includes manual input; clearing the packet log does not reset the totals.
- The serial panel is on the right. On the first run, the emulator stays in **Local** mode until you connect a port. It remembers the last successfully opened port and tries it once on subsequent starts. If the port is unavailable, the emulator stays in **Local** mode. **Disconnect** applies only to the current session; to forget the saved port, delete `%LOCALAPPDATA%/OpenMSLA Display Emulator/serial-port.txt`.
- Expanding the window gives the packet log more room for rows and bytes per line without scaling the text or the firmware display.
- The log shows packets in hex: `TX` is sent by the firmware, `RX COM` is received over the COM port, and `RX MAN` is entered manually. Each packet starts on a new line. Use the mouse wheel to scroll through the history, or **Clear** to clear it without interrupting communication.
- To enter bytes manually, type hex bytes with or without spaces and press **Send** or Enter. These bytes go only to the firmware's RX queue, even when a COM port is connected.

## Connect via com0com

1. Open one end of the virtual COM pair in your external application. Use the firmware's configured baud rate and **8N1**, with flow control disabled.
2. In the emulator, click **Port...**, select the other end of the pair, and click **Connect**. If the port is not listed, click **Refresh**. To disconnect, choose **Port... → Disconnect**.

## Compatibility

The emulator implements a subset of the Arduino, TFT_eSPI 2.5.43, and FT6336U APIs. It supports RGB565 output, pixel readback, basic and anti-aliased shapes, the built-in bitmap font, and mouse-driven touch input. Sprites, DMA, and physical SPI are not emulated. Firmware that uses other hardware APIs may require additions to `src/compat/`.

A passive buzzer on `BUZZER_PIN` can play tones through the default Windows audio output. Use `tone(pin, frequency, duration)` or `noTone(pin)` on the buzzer pin, or `ledcWriteTone(channel, frequency)` or `ledcWriteNote(channel, note, octave)` on an attached LEDC channel. Zero frequency stops the tone. PWM on other pins, including the display backlight, does not produce audio.

The emulator source is in `src/`; firmware and assets go in `emulated/`. The license for the code reused from TFT_eSPI is in [`src/third_party/tft_espi/license.txt`](src/third_party/tft_espi/license.txt).
