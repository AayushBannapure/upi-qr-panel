// SPDX-License-Identifier: MIT
//
// Board configuration for the local-only QR Control Panel.
//
// Target: ESP32 DevKit V1 (ESP32-WROOM-32, 4 MB flash) + ILI9341 2.8" SPI
// display. Edit the defaults here in Arduino IDE. PlatformIO builds may
// instead pass build flags, e.g. -DQR_ENABLE_TOUCH=0.
#pragma once

// ---------------------------------------------------------------------------
// Firmware identity
// ---------------------------------------------------------------------------
#ifndef QR_FW_VERSION
#define QR_FW_VERSION "2.0.0"
#endif

#ifndef QR_BOARD_NAME
#define QR_BOARD_NAME "esp32-ili9341"
#endif

// ---------------------------------------------------------------------------
// Display (ILI9341, VSPI: SCK=18, MISO=19, MOSI=23, CS=5)
//
// These are the reference wiring defaults for the DevKit V1. The panel is
// mounted portrait, so QR_TFT_ROTATION stays 0 (240 x 320).
// ---------------------------------------------------------------------------
#ifndef QR_TFT_ROTATION
#define QR_TFT_ROTATION 0
#endif
#ifndef QR_TFT_CS
#define QR_TFT_CS 5
#endif
#ifndef QR_TFT_DC
#define QR_TFT_DC 25
#endif
#ifndef QR_TFT_RST
#define QR_TFT_RST 33
#endif
#ifndef QR_TFT_BL
#define QR_TFT_BL -1  // -1 when the panel LED pin is tied to 3V3
#endif
#ifndef QR_SPI_SCK
#define QR_SPI_SCK 18
#endif
#ifndef QR_SPI_MISO
#define QR_SPI_MISO 19
#endif
#ifndef QR_SPI_MOSI
#define QR_SPI_MOSI 23
#endif
#ifndef QR_TFT_SPI_HZ
#define QR_TFT_SPI_HZ 27000000UL
#endif

// ---------------------------------------------------------------------------
// Touch panel (XPT2046). Set QR_ENABLE_TOUCH=0 to compile without a touch
// panel, or for Wokwi (which does not model the touch controller).
//
// GPIO34 is input-only and has no internal pull-up: the touch module must
// provide the IRQ pull-up.
// ---------------------------------------------------------------------------
#ifndef QR_ENABLE_TOUCH
#define QR_ENABLE_TOUCH 1
#endif
#ifndef QR_TOUCH_CS
#define QR_TOUCH_CS 27
#endif
#ifndef QR_TOUCH_IRQ
#define QR_TOUCH_IRQ 34
#endif

// ---------------------------------------------------------------------------
// Service button. GPIO0 is the BOOT button on the DevKit V1. Hold for 3 s to
// pair, 5 s to arm PIN reset, or 10 s to factory-reset.
// ---------------------------------------------------------------------------
#ifndef QR_BTN_PIN
#define QR_BTN_PIN 0
#endif

// ---------------------------------------------------------------------------
// Feature switches
// ---------------------------------------------------------------------------
#ifndef QR_ENABLE_WDT
#define QR_ENABLE_WDT 1
#endif

// ---------------------------------------------------------------------------
// Limits and timings
// ---------------------------------------------------------------------------
#define QR_CMD_MAX_LEN 160
#define QR_PIN_MAX_TRIES 5
#define QR_PIN_LOCK_MS (10UL * 60UL * 1000UL)
#define QR_ADMIN_IDLE_MS (10UL * 60UL * 1000UL)
#define QR_PIN_HASH_ROUNDS 10000
#define QR_PAIR_WINDOW_MS 90000UL
#define QR_HOLD_PAIR_MS 3000UL
#define QR_HOLD_PIN_RESET_MS 5000UL
#define QR_HOLD_RESET_MS 10000UL
#define QR_SECURE_GUARD_MS 15000UL
#define QR_DEF_SHOW_SEC 12
