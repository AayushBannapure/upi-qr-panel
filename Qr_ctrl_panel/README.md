# QR Control Panel

A small, self-contained payment screen for a shop counter. The ESP32 shows a UPI
QR code that already contains the amount, and the shop owner or cashier changes
that amount from a phone or laptop over Bluetooth. There is **no cloud, no
account, no Wi-Fi and no backend** — the firmware and one HTML page are the whole
product.

```
Phone / laptop (Chrome + Web Bluetooth)
        │  BLE, encrypted + bonded
        ▼
ESP32 DevKit V1 ──► ILI9341 240×320 display ──► QR with exact amount
```

**First time here? Go to [Get Started](#get-started).** It goes from parts to a
paid test in one pass.

## What it does

- Shows a UPI QR whose `am` field is the exact amount requested.
- Connects to a companion page that runs in any Chromium browser.
- Pairs with a 6-digit passkey shown on the panel, then stays bonded.
- Protects the UPI ID, shop name, mobile number and display time behind an owner
  PIN stored as a salted, iterated SHA-256 hash.
- Generates a one-time 8-digit recovery code when the owner PIN is created, so a
  forgotten PIN does not require erasing the shop profile.
- Lets a bonded phone unlock with the owner PIN and bill: type an amount, show it.
- Clears the QR with a screen tap, a short BOOT-button press, the web page, or
  automatically after the configured display time.
- Puts the display and backlight to sleep between payments, and runs the CPU at
  80 MHz, to stretch battery life.
- Keeps working with no internet, no router and no subscription.

## What it is not

- It does not confirm payments. A QR code cannot prove that money arrived; check
  your UPI app or bank notification for that.
- It is not a cloud fleet product. There is no remote dashboard and no SIM.

## Get Started

This is the end-to-end path: from a box of parts and a laptop to taking a real
payment. Follow it in order. Most steps take a few minutes and each one ends with
something you should **see** — if you do not see it, stop at that step and check
the note underneath instead of continuing.

First build: about 45 minutes. Each additional phone: about 5 minutes.

### 0. What you need

| Item | Note |
| --- | --- |
| ESP32 DevKit V1 | ESP32-WROOM-32, 4 MB flash. Not an S3, C3 or a different pin map. |
| ILI9341 2.8" 240×320 SPI display | Touch is optional. The panel is mounted portrait. |
| USB cable | Must carry data. Charge-only cables show no serial port. |
| Windows, macOS or Linux PC | With Arduino IDE 2.x installed. |
| Chrome or Edge | On the PC, and on any phone that will bill customers. |
| 10 jumper wires | 8 for a display-only build; add 2 for the touch module (power can be shared). |

You do **not** need Wi-Fi, a router, a cloud account, a server or an internet
connection at the counter. The panel and the page talk only to each other over
Bluetooth.

### 1. Install the software

1. Install [Arduino IDE 2.x](https://www.arduino.cc/en/software).
2. **Boards Manager** → search `esp32` → install **esp32 by Espressif Systems**
   (4.0.0 was used for testing).
3. **Library Manager** → install, one at a time:
   - **NimBLE-Arduino** by h2zero (2.6.0)
   - **Adafruit ILI9341** (1.7.1) — accept the prompts for **Adafruit GFX
     Library** and **Adafruit BusIO**
   - **XPT2046_Touchscreen** by Paul Stoffregen — only if your display has a
     touch controller
4. Install Chrome or Edge if the PC does not already have one.

**You should see:** `Tools → Board → ESP32 Arduino → ESP32 Dev Module` in the
menu.

### 2. Wire the display

Unplug USB before touching any wire. Use 3.3 V only.

| ILI9341 | ESP32 |
| --- | --- |
| VCC | 3V3 |
| GND | GND |
| CS | GPIO5 |
| RST | GPIO33 |
| D/C | GPIO25 |
| MOSI | GPIO23 |
| SCK | GPIO18 |
| MISO | GPIO19 |
| LED | 3V3 |

Touch module, if you have one: **CS → GPIO27**, **IRQ → GPIO34**, VCC/GND to
3V3/GND, and MOSI/MISO/SCK shared with the display above.

**You should see:** after plugging USB back in, the screen's backlight glows.
Nothing is drawn yet — that is normal until the firmware is flashed.

### 3. Flash the firmware

1. Open `Qr_cntrl_panel.ino` from this folder.
2. Set these in the **Tools** menu:

   | Setting | Value |
   | --- | --- |
   | Board | ESP32 Dev Module |
   | Flash Size | 4MB |
   | Partition Scheme | Default 4MB with spiffs (1.2MB APP/1.5MB SPIFFS) |
   | Upload Speed | 921600 (use 460800 if uploads fail) |
   | Port | the board's USB port, for example COM6 |

3. Click **Upload** and wait for `Done uploading`.
4. Open **Serial Monitor** at **115200** baud.

**You should see:** the panel draws **SET UP THIS PANEL**, and the Serial Monitor
prints the firmware version (`2.0.0`). If the screen stays blank, recheck the
wiring table and the display's RST wire.

Display without touch? Set `QR_ENABLE_TOUCH` to `0` in `src/board_config.h` and
upload again. That is the only change needed.

### 4. Start the control page

On the PC, in this folder:

```powershell
powershell -ExecutionPolicy Bypass -File tools\serve.ps1
```

Leave that window open. It serves the page at `http://localhost:8000` and opens
your browser.

**You should see:** a page titled **QR Panel** with the heading *Connect your
payment panel* and one **Connect over Bluetooth** button.

Two rules that matter:

- Open it through `http://localhost:8000`, not by double-clicking the HTML file.
  Chrome blocks Bluetooth on `file://` pages.
- `localhost` only works on the PC running the script. To bill from a phone, put
  `src/qr_controller.html` on any HTTPS host (see *Open the companion page*).

### 5. Pair the panel

1. On the panel, hold **BOOT** for 3 seconds and release when the screen says
   `RELEASE: PAIR`.
2. On the page, tap **Connect over Bluetooth** and pick the entry that starts
   with `UPI-QR-`.
3. Type the **6-digit code** the panel is showing into the browser prompt.

**You should see:** the page switches to **Shop setup** and asks for an owner
PIN. The panel briefly shows `PHONE PAIRED`.

Pairing stays open for 90 seconds. If the code disappears, hold BOOT for 3
seconds again. This phone is now *bonded* — next time it reconnects without the
button and without the code.

### 6. Create the owner PIN and save the recovery code

1. Enter a **4–8 digit PIN** (6 or more is better) and tap **Set PIN & unlock**.
2. A dialog shows an **8-digit recovery code**.

**You should see:** the dialog. Copy the code now, and store it where the shop
owner can find it — a password manager, a safe, or paper in the cash box.

This code is shown **once**. It is not stored on the phone and cannot be
displayed again. It is also the only way to reset a forgotten PIN without
erasing the shop details. If it is lost, the fallback is the 5-second BOOT hold
on the panel.

### 7. Fill in the shop details

Open **UPI and shop details** and fill in:

| Field | Example | Note |
| --- | --- | --- |
| UPI ID | `ravitea@okhdfcbank` | Must be a valid UPI handle, lowercase. |
| Display name | `Ravi Tea Stall` | Printed on the panel above the QR. |
| Mobile | `9876543210` | Optional. |
| Show QR for | `12` | Seconds before the panel clears and sleeps (5–300). |

Tap **Save to panel**.

**You should see:** the setup card gives way to the **amount keypad**, and the
Customer display card shows the shop name. Billing stays locked until a UPI ID
is saved — an empty keypad here means the UPI ID was rejected.

### 8. Take a test payment

1. Type `1` with the keypad (the page shows `₹1`).
2. Tap **Show on panel**.
3. Point any UPI app at the panel — it should open with **₹1.00** already filled
   in. Do not confirm the payment.

**You should see:** the QR on the panel, `₹1.00` under it, and the same amount in
the page's Customer display card.

Now clear it: tap the **panel's screen** once, or tap **Clear screen** in the
page. After 12 seconds the panel clears and sleeps on its own.

### 9. Hand it to a cashier

The panel has one shared access code: the owner PIN. Whoever is at the counter
types it once per session, then bills without touching settings.

- To bill: open the page, connect, enter the PIN and tap **Unlock**. The keypad
  replaces the setup card.
- Type the amount and tap **Show on panel**. That is the whole loop.
- Save repeat prices as **Quick amounts** - a single tap sends them.
- Unlock also opens the settings. Change what you need, then tap **LOCK DEVICE**.
- Unlock ends by itself after 10 minutes without activity, or when the phone
  disconnects. You then enter the PIN again before billing.
- The panel screen stays black until an amount is sent. That is sleep, not a
  fault; the QR appears the moment you tap **Show on panel**.

If the PIN should not be shared, keep the phone with the owner and pair a second
phone only for them. Both phones still need the PIN to reach the keypad.

### Before you call it done

- [ ] First boot draws **SET UP THIS PANEL**
- [ ] Holding BOOT for 3 s shows **PAIRING MODE** with a 6-digit code
- [ ] Owner PIN is set and the 8-digit recovery code is stored off the phone
- [ ] Keypad appeared only after the UPI ID was saved
- [ ] A test QR opens a UPI app with the exact amount prefilled
- [ ] The panel clears and sleeps after the configured seconds
- [ ] A second phone pairs and can bill after entering the owner PIN

### If a step fails

| Where it stopped | Look at |
| --- | --- |
| No USB port in Arduino IDE | The cable, or install the CP210x/CH340 driver. |
| Upload errors out | Close the Serial Monitor, try 460800 baud, or hold BOOT and tap RESET. |
| Screen blank after flashing | Wiring table, especially RST to GPIO33 and CS to GPIO5. |
| Page says Bluetooth unavailable | Open `http://localhost:8000`, use Chrome or Edge, not Safari. |
| The panel is not in the device list | Hold BOOT for 3 s; the panel must be awake and in range. |
| No keypad after setup | The UPI ID was rejected, or owner access is locked. Save a valid `name@bank` handle, then tap **Unlock**. |
| `serve.ps1` says the port is taken | An older PowerShell window is still running. Close it, or start once with `-Port 8001`. |
| Chrome shows no Bluetooth devices at all | Turn Bluetooth on in the OS, and use Chrome or Edge (not Safari or Firefox). |
| QR will not scan | Shorten the shop name or note. |
| PIN forgotten | 8-digit recovery code, or hold BOOT for 5 s for a 30-second reset window. |

The full symptom list is in **Troubleshooting** below.

## Repository layout

| Path | Purpose |
| --- | --- |
| `Qr_cntrl_panel.ino` | Arduino IDE entry point; the sketch folder is the repo root. |
| `src/main.cpp` | Complete ESP32 firmware: display, BLE, settings, PIN. |
| `src/qr_controller.html` | Companion app. Single file — HTML, CSS and JS. |
| `src/board_config.h` | Pins, limits, timings and feature switches. |
| `src/qr_core.*` | Pure validation / amount / URI logic, shared with tests. |
| `src/sha256.*` | Small SHA-256 used for the owner-PIN and recovery-code hashes. |
| `test/test_core/` | Native Unity tests for `qr_core` and SHA-256. |
| `tools/serve.ps1` | Tiny localhost server for the companion page. |
| `diagram.json`, `wokwi.toml` | Optional Wokwi wiring for the display. |
| `platformio.ini` | Optional PlatformIO environments and host tests. |
| `Done/` | Old experiments and earlier versions, kept for reference. |

The hand-off folder (`share/Qr_ctrl_panel`) ships `Qr_cntrl_panel.ino`, `src/`,
`test/`, `tools/`, `platformio.ini`, `LICENSE` and this README. `Done/` and the
optional Wokwi files stay in the development folder.

## Hardware

- **MCU:** ESP32 DevKit V1 (ESP32-WROOM-32, 4 MB flash). The pin map below
  matches the common DOIT DevKit V1. Select the board's USB serial port in
  Arduino IDE, for example COM6. This firmware needs the classic ESP32: the
  ESP32-S3 has a different pin map.
- **Display:** ILI9341 2.8" 240×320 SPI module (with or without touch), mounted
  portrait.
- **Touch (optional):** XPT2046 controller on the same SPI bus.
- **Button:** the board's built-in BOOT button (GPIO0). No extra parts.
- **Power:** USB, or a single Li-ion cell with a TP4056-class charger and a clean
  3.3 V supply. The backlight is the largest load, so switch it off when idle.

### Wiring

The firmware uses the DevKit V1 VSPI pins (SCK 18, MISO 19, MOSI 23), which
matches the reference wiring and leaves the USB pins free.

| ILI9341 | ESP32 DevKit V1 | Notes |
| --- | --- | --- |
| VCC | 3V3 | 3.3 V only |
| GND | GND | |
| CS | GPIO5 | |
| RST | GPIO33 | |
| D/C | GPIO25 | |
| MOSI | GPIO23 | |
| SCK | GPIO18 | |
| MISO | GPIO19 | Optional for a display-only panel |
| LED | 3V3 | Or a transistor to a spare GPIO for dimming |

| XPT2046 touch | ESP32 DevKit V1 | Notes |
| --- | --- | --- |
| CS | GPIO27 | |
| IRQ | GPIO34 | Input-only pin; the module must provide the pull-up |
| VCC / GND | 3V3 / GND | |
| MOSI / MISO / SCK | shared with display | |

The BOOT button is already connected to GPIO0 on the DevKit V1. Use 3.3 V logic
throughout; do not feed 5 V signals into the panel.

#### Power notes

- A 240×320 display with the backlight on can draw far more than the ESP32. For a
  battery build, use a panel with a backlight enable pin and drive it from a
  transistor, or accept shorter runtime.
- The firmware sleeps the panel and the backlight after each payment when
  `QR_TFT_BL` is set to a GPIO. It is `-1` by default because most modules tie
  the LED pin to 3V3.
- Measure your own build. Runtime depends almost entirely on display brightness,
  how long a QR stays on screen, and battery capacity.
- Put the electronics in a ventilated enclosure with a clear window over the
  screen. Keep the antenna end of the board away from metal.

## Build and flash

### Arduino IDE (recommended)

1. Install [Arduino IDE 2.x](https://www.arduino.cc/en/software).
2. In **Boards Manager**, install **esp32 by Espressif Systems** (tested with
   4.0.0).
3. In **Library Manager**, install:
   - **NimBLE-Arduino** by h2zero (2.6.0)
   - **Adafruit ILI9341** (1.7.1) — accept **Adafruit GFX Library** and
     **Adafruit BusIO** when it offers them
   - **XPT2046_Touchscreen** by Paul Stoffregen (1.4.0) — only for touch panels
4. Open `Qr_cntrl_panel.ino`. The sketch is this folder; Arduino IDE compiles
   everything under `src/` automatically, so no build flags are needed.
5. Select **Tools → Board → ESP32 Arduino → ESP32 Dev Module** and set:

   | Setting | Value |
   | --- | --- |
   | Flash Size | 4MB |
   | Partition Scheme | `Default 4MB with spiffs (1.2MB APP/1.5MB SPIFFS)` |
   | Upload Speed | 921600 (drop to 460800 if uploads fail) |
   | Port | the board's USB serial port, for example COM6 |

6. Click **Upload**, then open **Serial Monitor** at 115200 baud.

The command-line equivalent (handy for CI) is:

```bash
arduino-cli compile -b "esp32:esp32:esp32:FlashSize=4M,PartitionScheme=default" .
```

For a display without a touch controller, change `QR_ENABLE_TOUCH` to `0` in
`src/board_config.h` and upload again. There is no separate "notouch" sketch.

The first boot shows **SET UP THIS PANEL**. Nothing needs to be flashed or
configured by hand; setup happens over Bluetooth.

### PlatformIO (optional)

The same sources also build with [PlatformIO](https://platformio.org/), which is
convenient for the host unit tests:

```bash
pio run -e esp32-devkit-v1            # compile
pio run -e esp32-devkit-v1 -t upload  # flash over USB
pio run -e esp32-devkit-v1-notouch    # display-only variant
pio test -e native                    # unit tests on the PC
```

If auto-detection picks the wrong port, change `upload_port` in
`platformio.ini`. On Windows, if the toolchain prints encoding errors, set
`$env:PYTHONIOENCODING='utf-8'` before running PlatformIO.

## Open the companion page

Web Bluetooth requires a secure page. `localhost` counts as secure; a random
`http://` address or opening the file directly usually does not.

### Option A — Windows helper (no Python, no Node)

```powershell
powershell -ExecutionPolicy Bypass -File tools\serve.ps1
```

It serves `src/qr_controller.html` at <http://localhost:8000> and opens your
browser. Use Chrome or Edge.

### Option B — any static host

Put `src/qr_controller.html` on GitHub Pages, Netlify, an internal HTTPS server,
or the VS Code Live Server extension. Only that one file is needed.

### Browser support

| Platform | Works |
| --- | --- |
| Android — Chrome, Edge, Samsung Internet | Yes |
| Windows — Chrome, Edge | Yes |
| macOS / Linux — Chrome, Edge | Yes |
| iPhone / iPad — Safari or Chrome | No (Apple does not expose Web Bluetooth) |

## First-time setup

1. Power the panel. It advertises as `UPI-QR-XXXXXX`.
2. Hold the **BOOT** button for 3 seconds and release. The screen says
   **PAIRING MODE** and shows a 6-digit code.
3. Open the companion page, tap **Connect over Bluetooth**, and choose the
   `UPI-QR-…` device.
4. Enter the 6-digit code shown on the panel when your phone or computer asks.
5. On the page, create a 4–8 digit **owner PIN**. Prefer 6 or more digits.
6. A dialog shows an **8-digit recovery code** once. Copy it somewhere private;
   it is not stored on the phone and cannot be shown again.
7. Enter your **UPI ID**, display name, optional mobile number and display time,
   then tap **Save to panel**.
8. Type an amount and tap **Show on panel**. The QR now contains that amount.

The pairing window lasts 90 seconds. A phone that is already bonded reconnects
without pressing the button and without re-entering the passkey.

## Daily use

- **Billing** needs a bonded phone plus the owner PIN. Once unlocked, the page
  shows amounts, adds a note and clears the screen.
- **Owner access** is needed to change the UPI profile, display name, mobile,
  display time, PIN or Bluetooth bonds.
- Owner access locks after 10 minutes without activity, when the phone
  disconnects, or when you tap **LOCK DEVICE**.

### Panel controls

| Action | Result |
| --- | --- |
| Tap the screen while a QR is shown | Clear it |
| Short press BOOT while a QR is shown | Clear it |
| Short press BOOT while idle | Show device name and firmware for 2.5 s |
| Hold BOOT 3 s, release | Open a 90-second pairing window |
| Hold BOOT 5 s, release | Arm PIN reset for 30 seconds; profile and bonds are kept |
| Hold BOOT 10 s, release | Factory reset: erase settings and all bonds |
| Touch and hold the idle or setup screen for 5 s | Same as the 5-second BOOT hold (touch builds only) |
| Let the display timer expire | Clear the QR and sleep the panel |

While the button is held, the screen walks through `RELEASE: PAIR` (3 s),
`RELEASE: PIN RESET` (5 s) and `RELEASE: RESET` (10 s). Release at the step you
want. A tap used to dismiss a live QR never counts towards the PIN-reset hold.

A factory reset cannot be undone. You will need to pair and set the panel up
again. The 5-second PIN reset is the non-destructive recovery path.

## If you forget the owner PIN

There are two ways to recover. Neither one erases the UPI ID, shop name, mobile
number, display time or Bluetooth bonds.

**Recovery code.** Open the page, connect, tap **Forgot PIN?** and enter the
8-digit code shown when the PIN was created. A correct code consumes the
recovery code, logs the phone out of owner settings and shows **Create New PIN**.
The new PIN generates a fresh recovery code, shown once.

**Physical button.** Hold BOOT for about 5 seconds until the screen says
`RELEASE: PIN RESET`, then release. The panel arms a 30-second reset window and
sends `EVT PIN_RESET_ARMED`; the page switches to **Create New PIN**. Set the new
PIN from the connected page within that window.

Five wrong PIN or recovery-code attempts share one 10-minute lockout. A
recovery code can only be used once.

## Bluetooth protocol

This is intentionally small so the panel can be controlled by the bundled page
or by your own tool. Values are plain text, one command per line, `KEY=value`.
The command characteristic accepts up to 160 characters.

| Command | Who | Response |
| --- | --- | --- |
| `GET` | bonded | Full state: `DEV`, `HW`, `FW`, `UPI`, `NAME`, `MOB`, `NOTE`, `SHOW`, `PIN`, `PUK`, `PINRESET`, `ADMIN`, `MODE`, `AMT`, `PAIRSEC`, then `OK GET` |
| `AMT=150.50` | bonded | `OK AMT=150.50`; `AMT=0` clears |
| `NOTE=Order 42` | bonded | `OK NOTE=Order 42` |
| `CLR` | bonded | `OK AMT=0.00` |
| `LOGIN=123456` | owner | `OK LOGIN` or `ERR WRONG PIN (n tries left)` |
| `LOGOUT` | owner | `OK LOGOUT` |
| `SETPIN=123456` | first use, owner, or armed reset | `PUK=<8 digits>` then `OK PIN SET`; the PUK line is sent once |
| `RESETPIN=12345678` | bonded, no login | `PIN=NOTSET`, `PUK=NOTSET`, `PINRESET=0`, `ADMIN=0`, `MODE=setup`, then `OK PIN RESET` |
| `UPI=shop@okhdfcbank` | owner | `OK UPI=…` |
| `NAME=Ravi Tea Stall` | owner | `OK NAME=…` |
| `MOB=9876543210` | owner | `OK MOB=…` |
| `SHOW=12` | owner | `OK SHOW=12` (5–300 seconds) |
| `UNPAIR` | owner | `OK UNPAIR`, removes all Bluetooth bonds |
| `DIAG` | bonded | Firmware, hardware ID, mode, PIN state, admin state, uptime, heap, MTU |
| `HELP` | bonded | Short command list, including `SETPIN=` and `RESETPIN=` |

State lines use `KEY=value`; success replies start with `OK`, failures with
`ERR`. The panel also pushes `EVT CLEARED` and `EVT SCREEN_OFF` when the QR is
dismissed, and `EVT PIN_RESET_ARMED` when the 5-second button hold opens the
30-second window. `PINRESET=1` and `PINRESET=0` report that window's state.

Recovery errors are deliberately specific enough to be useful on the page:

```text
ERR WRONG PUK (<n> tries left)
ERR WRONG PUK - LOCKED <sec>s
ERR PUK NOT SET
ERR LOGIN REQUIRED OR ARM PIN RESET
ERR STORAGE: PIN not saved
```

GATT UUIDs:

```
service  7a1c0001-5d4e-4b7a-9c1e-3f2a6b8d0001
command  7a1c0002-5d4e-4b7a-9c1e-3f2a6b8d0001   write, encrypted, authenticated
status   7a1c0003-5d4e-4b7a-9c1e-3f2a6b8d0001   read + notify, encrypted
```

## Security model

- BLE uses LE Secure Connections with MITM protection and bonding. The passkey
  is random per pairing attempt and is shown only on the panel.
- Commands and status are rejected until the link is encrypted and authenticated.
- A new phone can only pair inside a 90-second window opened by the physical
  button. Connecting outside that window is disconnected.
- The owner PIN is never stored. A random 16-byte salt and 10,000 rounds of
  SHA-256 are stored in NVS. Five wrong attempts lock owner login for 10 minutes.
- The recovery code is an 8-digit value with its own 16-byte salt and 10,000
  SHA-256 rounds. It is shown once, verified in constant time, and consumed on
  success. PIN and recovery attempts share the same five-try lockout.
- `RESETPIN` removes only the PIN and recovery NVS keys and clears the owner
  session. UPI profile, shop name, mobile, note, display time and Bluetooth bonds
  stay intact. Only the 10-second factory reset erases everything.
- Unlock is per BLE session and the whole page follows it: the keypad only
  appears after a correct PIN, so a bonded phone cannot bill without it. The PIN
  covers both the payment profile and the amount screen.
- Physical access is the root of trust. Someone who can open the enclosure can
  read or erase NVS. For high-value deployments, enable ESP32 flash encryption and
  secure boot, and seal the case.

No payment data or customer data is collected, transmitted or stored.

## Configuration

Edit `src/board_config.h`. With PlatformIO you can alternatively pass `-D` build
flags for the same names:

| Define | Default | Meaning |
| --- | --- | --- |
| `QR_TFT_CS`, `QR_TFT_DC`, `QR_TFT_RST` | 5, 25, 33 | Display control pins |
| `QR_SPI_SCK`, `QR_SPI_MISO`, `QR_SPI_MOSI` | 18, 19, 23 | SPI bus |
| `QR_TFT_ROTATION` | 0 | 0 = portrait (240×320); 1 = landscape |
| `QR_TFT_BL` | -1 | Backlight GPIO, or -1 when tied to 3V3 |
| `QR_TFT_SPI_HZ` | 27 MHz | Display SPI clock |
| `QR_ENABLE_TOUCH` | 1 | Set to 0 for a display-only build |
| `QR_TOUCH_CS`, `QR_TOUCH_IRQ` | 27, 34 | Touch controller pins |
| `QR_BTN_PIN` | 0 | Service button |
| `QR_PIN_HASH_ROUNDS` | 10000 | PIN/recovery-code hashing work factor |
| `QR_PIN_MAX_TRIES` | 5 | Wrong PIN or recovery-code attempts before lockout |
| `QR_PIN_LOCK_MS` | 600000 | Lockout duration (10 minutes) |
| `QR_HOLD_PAIR_MS` | 3000 | BOOT hold for pairing mode |
| `QR_HOLD_PIN_RESET_MS` | 5000 | BOOT hold to arm a 30-second PIN reset |
| `QR_HOLD_RESET_MS` | 10000 | BOOT hold for factory reset |
| `QR_PAIR_WINDOW_MS` | 90000 | Pairing window |
| `QR_DEF_SHOW_SEC` | 12 | Default QR display time |

Example display-only build:

```text
Arduino IDE  set QR_ENABLE_TOUCH to 0 in src/board_config.h
PlatformIO   pio run -e esp32-devkit-v1-notouch
```

## Troubleshooting

| Symptom | Check |
| --- | --- |
| Page says Web Bluetooth is unavailable | Use Chrome/Edge, and open it from `localhost` or HTTPS. |
| No device appears in the chooser | The panel must be powered and within range; hold BOOT for 3 s to open pairing mode. |
| Pairing prompt never shows a code | The panel was not in pairing mode, or the screen is asleep. Open pairing mode again. |
| Arduino IDE: `NimBLE…h` / `ILI9341…h` not found | Install the libraries from the list above in **Library Manager**. |
| Arduino IDE: sketch is too big | Select Flash Size **4MB** and the `Default 4MB with spiffs` partition scheme. |
| Arduino IDE upload fails | Close the Serial Monitor first, try 460800 baud, and check the port. Hold BOOT and tap RESET to enter download mode. |
| `ERR LOGIN REQUIRED` | Tap **Unlock** and enter the owner PIN. |
| `ERR LOCKED` | Five wrong PIN or recovery-code attempts. Wait 10 minutes, or use the recovery code or 5-second BOOT hold. |
| `ERR WRONG PUK` | Check the 8-digit code; it is consumed after one successful use. |
| `ERR PUK NOT SET` | This panel predates recovery codes. Use the 5-second BOOT hold to create a new PIN. |
| `ERR STORAGE` | The NVS write failed; the old PIN is still active. Retry, and check flash health. |
| Wrong colours / blank display | Check the wiring table above; some modules need `TFT_RST` tied high or a different rotation. |
| Touch does nothing | Set `QR_ENABLE_TOUCH 1` in `src/board_config.h` and check CS/IRQ; no calibration is required because any tap clears the QR. |
| QR is too dense to scan | Shorten the shop name or note, or increase the physical display size. |
| `pio` encoding errors on Windows | `$env:PYTHONIOENCODING='utf-8'` |
| Build output disappears mid-build | Close other PlatformIO/VS Code tasks, or set `PLATFORMIO_BUILD_DIR` to a local temp directory. |

## Tests

```bash
pio test -e native
```

Covers amount parsing (including limits and malformed input), Indian rupee
formatting, UPI ID/mobile/PIN validation, UPI URI construction,
percent-encoding, and SHA-256 known-answer vectors (including in-place
hashing, which the PIN stretch loop relies on).

## Wokwi (optional)

The simulator needs a `diagram.json` and a `wokwi.toml` that wire an ESP32 DevKit
V1 to an ILI9341; neither is shipped with this folder. If you add them, build
first, then start the Wokwi simulator. Wokwi does not emulate Bluetooth or the
XPT2046, so it is useful for checking the display and boot screens only; set
`QR_ENABLE_TOUCH` to `0` for simulator builds.

`wokwi.toml` points at the PlatformIO output. If you build with Arduino IDE
instead, use **Sketch → Export Compiled Binary** and point `firmware` at
`build/esp32.esp32.esp32/Qr_cntrl_panel.ino.bin`.

## License

MIT. See the SPDX headers in the source files.
