// SPDX-License-Identifier: MIT
//
// QR Control Panel - Arduino IDE entry point.
//
// The firmware itself lives in src/main.cpp so that the PlatformIO build and
// the native unit tests can share exactly the same sources. Arduino IDE
// compiles everything under src/ automatically; setup() and loop() are
// defined in src/main.cpp.
//
// Quick start:
//   1. Tools > Board: "ESP32 Dev Module"
//   2. Tools > Flash Size: 4MB
//   3. Tools > Partition Scheme: "Default 4MB with spiffs"
//   4. Tools > Upload Speed: 921600 (use 460800 if uploads fail)
//   5. Install the libraries listed in README.md, then Upload.
//
// Display-only panels: set QR_ENABLE_TOUCH to 0 in src/board_config.h.

// Intentionally empty. See src/main.cpp.
