# Windows display emulator implementation plan

> Execute in the current session, one verified milestone at a time.

**Goal:** Build a native Windows emulator for the unchanged `msla-display` PlatformIO application.

**Architecture:** Compile the copied application against host compatibility headers and link `setup()`/`loop()` to a separate entry point. Back the display with RGB565 pixels; SFML presents the pixels and the local serial panel without changing firmware behavior.

**Tech stack:** CMake, GCC/MinGW-w64, C++17 with GNU extensions, SFML 2.6.2.

**Spec:** The architecture and four-step plan approved in the conversation. Work in a standalone sibling directory so no worktree or firmware change is needed.

## Global constraints

- Preserve the complete relative paths and bytes of copied `src/`, `include/`, and `data/` under `emulated/`. Never patch or force-include anything into the firmware files to supply `main()`.
- Target the ST7796 profile in `emulated/include/User_Setup.h`; reference the installed TFT_eSPI 2.5.43 for the implemented subset, not full ESP32/SPI emulation.
- Serial is an in-process byte stub. No Windows COM or com0com dependency, soft printer model, or remote action.
- Use disposable local verification probes rather than adding a permanent test suite to a project with no existing tests. No Git mutations in the original project.

## Review focus

- A working directory other than the executable's directory must not break `/logo.rgb565`.
- A partially clipped image must keep its original row stride; a partially clipped read must not overwrite pixels outside the visible subrectangle.
- `pushRect()` must ignore but preserve the swap flag; `readRect()` must use the wire order required for round-tripping it.
- Losing focus or releasing outside the display must release a previously pressed touch.
- Serial must accept binary bytes (including NUL), use shared port state for `HardwareSerial OrchestratorSerial = Serial`, and leave invalid hex input out of RX.

## Milestones

### 1. Copy and toolchain

- [ ] Copy `msla-display/{src,include,data}` without flattening, excluding project/toolchain output. Compare the three trees with `git diff --no-index --exit-code` (or SHA-256 for binary and text files).
- [ ] Check the original with `pio run -e esp32dev`; run no flash or remote deployment commands.
- [ ] In `CMakeLists.txt`, use a firmware object target compiled against `src/compat/`, `emulated/src`, and `emulated/include`; keep the SFML target separate. Discover an installed SFML 2.6.2 or fetch a pinned upstream revision. Stage the `data` directory next to the executable on normal builds, including data-only updates.

### 2. Runtime compatibility

- [ ] Exercise the missing host contracts with a disposable probe: Arduino `String(2U, 2) == "10"`, `String(1.25, 2) == "1.25"`, serial copies share RX/TX, and opening `/logo.rgb565` gives a seekable binary file with the same bytes as `data/logo.rgb565`. Reject paths that escape the asset root.
- [ ] Implement `src/compat/Arduino.h`, `HardwareSerial.h`, `FS.h`, `LittleFS.h` and `freertos/{FreeRTOS,semphr}.h` plus a host runtime in `src/`. Provide monotonic Arduino time, LEDC brightness, filesystem root configuration, and serial byte transport.
- [ ] Probe the runtime again, including NUL bytes, independent ports and a launch working directory outside the asset root.

### 3. Display and touch contracts

- [ ] Probe `TFT_eSPI`: after `setRotation(1)` dimensions are 480×320; clipped blits preserve stride; `readRect()` returns `0x00F8` for red and `pushRect()` restores red regardless of the swap flag; font 1 at scale 2 measures `"AB"` as 24×16; transparent text and anti-aliased shape samples match upstream.
- [ ] Implement `src/compat/TFT_eSPI.h` and display implementation files with a canonical 320×480 RGB565 framebuffer. Expose readback and rotation to the SFML viewer. Reuse relevant upstream routines and the font table with license notices. Cover the complete observed firmware method set before common extras (lines, rectangles, circles).
- [ ] Probe `FT6336U`: no touch, press, hold and release; mapping from displayed coordinates to raw sensor coordinates and back matches `ui/util.h`. Implement `src/compat/FT6336U.h` and host input state.
- [ ] Link and run unmodified firmware in the Windows executable; exercise readback, alpha images and TFT metrics before UI acceptance.

### 4. Window, serial panel, acceptance

- [ ] In `src/main.cpp`, own the window and runtime lifecycle; call firmware `setup()` once and `loop()` repeatedly on the window thread. Present a nearest-neighbor screen texture with backlight brightness.
- [ ] Draw a sidebar with TX hex, an RX hex field and a button to inject the status reply. Route the reply through RX, not through an internal call to the firmware. Convert mouse coordinates from the preview bounds; release on button up or focus loss.
- [ ] Run a clean MinGW build from the copied firmware and asset directories. Launch the resulting `.exe` outside the build directory, see `Loading...` and TX `FF 55 01 00 0A 36`, inject the reply `FF 55 01 00 0B 31`, and use the mouse to open settings. Verify close and resize; compare the source copies again.
- [ ] Review the final change and include minimal build/run instructions with the project. State hardware comparison separately if no physical LCD was used.
