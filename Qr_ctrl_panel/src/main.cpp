// SPDX-License-Identifier: MIT
//
// QR Control Panel - ESP32 firmware (local / Bluetooth only)
//
// A merchant-controlled UPI QR display:
//   * exact amount encoded into the payment QR
//   * local control over Bluetooth LE (secure connections + 6-digit passkey)
//   * owner settings protected by a salted, iterated PIN hash
//   * screen sleeps between payments to save power
//
// There is no Wi-Fi, no cloud account and no backend. The companion page is
// src/qr_controller.html and uses the browser's Web Bluetooth API.

#include <Arduino.h>
#include <SPI.h>
#include <ctype.h>
#include <stdio.h>

#include <Adafruit_GFX.h>
#include <Adafruit_ILI9341.h>
#include <Preferences.h>
#include <esp_mac.h>
#include <esp_random.h>
#include <esp_system.h>
#include <esp_idf_version.h>
#include <esp_task_wdt.h>
#include <qrcode.h>

#include <NimBLEDevice.h>

#include "board_config.h"
#include "qr_core.h"
#include "sha256.h"

#if QR_ENABLE_TOUCH
#include <XPT2046_Touchscreen.h>
#endif

// ---------------------------------------------------------------------------
// Bluetooth GATT contract (also used by src/qr_controller.html)
// ---------------------------------------------------------------------------
#define SVC_UUID "7a1c0001-5d4e-4b7a-9c1e-3f2a6b8d0001"
#define CMD_UUID "7a1c0002-5d4e-4b7a-9c1e-3f2a6b8d0001"
#define STATUS_UUID "7a1c0003-5d4e-4b7a-9c1e-3f2a6b8d0001"

// ---------------------------------------------------------------------------
// Screen geometry (240 x 320 portrait, QR_TFT_ROTATION 0)
// ---------------------------------------------------------------------------
#define SCR_W 240
#define SCR_H 320
#define TOP_H 58
#define BOT_H 66
#define MID_Y TOP_H
#define MID_H (SCR_H - TOP_H - BOT_H)
#define BOT_Y (SCR_H - BOT_H)

static_assert(QR_HOLD_PAIR_MS < QR_HOLD_PIN_RESET_MS,
              "Pair hold must be shorter than PIN recovery hold");
static_assert(QR_HOLD_RESET_MS > QR_HOLD_PIN_RESET_MS,
              "Factory reset hold must exceed PIN recovery hold");

constexpr uint16_t rgb(uint8_t r, uint8_t g, uint8_t b) {
  return ((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3);
}
const uint16_t C_IVORY = rgb(247, 248, 244);
const uint16_t C_INK = rgb(13, 18, 22);
const uint16_t C_FOREST = rgb(25, 39, 56);
const uint16_t C_DEEP = rgb(17, 29, 43);
const uint16_t C_GOLD = rgb(230, 205, 158);
const uint16_t C_BRASS = rgb(181, 138, 60);
const uint16_t C_CREAM = rgb(239, 245, 242);
const uint16_t C_TEXT = rgb(48, 59, 65);
const uint16_t C_MUTED = rgb(120, 136, 143);
const uint16_t C_ERR = rgb(181, 67, 67);

// ---------------------------------------------------------------------------
// Persistent settings
// ---------------------------------------------------------------------------
struct Settings {
  char upi[51];
  char name[41];
  char mobile[11];
  char note[26];
  uint8_t showSec;
  bool pinSet;
  uint8_t pinSalt[16];
  uint8_t pinHash[32];
  bool pukSet;
  uint8_t pukSalt[16];
  uint8_t pukHash[32];
};

struct Session {
  bool admin;
  uint32_t connId;
  uint32_t lastActive;
};

struct CmdMsg {
  char text[QR_CMD_MAX_LEN + 1];
};

Adafruit_ILI9341 tft(QR_TFT_CS, QR_TFT_DC, QR_TFT_RST);
#if QR_ENABLE_TOUCH
XPT2046_Touchscreen ts(QR_TOUCH_CS, QR_TOUCH_IRQ);
#endif
Preferences prefs;
Settings cfg;
Session session;
QueueHandle_t cmdQueue = nullptr;

uint32_t amountPaise = 0;
char note[26] = "";
uint8_t pinFails = 0;
uint32_t pinLockUntil = 0;
uint32_t pinResetUntil = 0;

volatile bool pairingMode = false;
uint32_t pairingUntil = 0;
uint32_t pairPasskey = 0;

char deviceName[24] = "UPI-QR";
char deviceUid[16] = "000000000000";

// BLE state is written by the NimBLE task and consumed by loop().
volatile bool bleConnected = false, bleSecure = false, pairedThisConn = false;
volatile bool evPasskey = false, evKick = false, evPaired = false, evLink = false,
              evSendState = false;
volatile uint16_t bleConnHandle = 0xFFFF, bleMtu = 23;
volatile uint32_t bleConnId = 0, bleConnectedAt = 0;

// Display state
enum Mode : uint8_t { M_OFF, M_QR, M_PAIR, M_SETUP, M_MSG };
Mode mode = M_OFF;
bool dirty = true, needCountdown = false, panelOn = true;
uint32_t modeUntil = 0;
char msgText[40] = "";

// ---------------------------------------------------------------------------
// Small helpers
// ---------------------------------------------------------------------------
static void copyStr(char *dst, size_t cap, const char *src) {
  if (!cap) return;
  strlcpy(dst, src ? src : "", cap);
}

static void trim(char *s) {
  char *p = s;
  while (*p == ' ' || *p == '\t') p++;
  if (p != s) memmove(s, p, strlen(p) + 1);
  size_t n = strlen(s);
  while (n && (s[n - 1] == ' ' || s[n - 1] == '\t' || s[n - 1] == '\r')) s[--n] = 0;
}

static void toUpper(char *s) {
  for (; *s; ++s) *s = static_cast<char>(toupper(static_cast<unsigned char>(*s)));
}

static void toLower(char *s) {
  for (; *s; ++s) *s = static_cast<char>(tolower(static_cast<unsigned char>(*s)));
}

// ---------------------------------------------------------------------------
// Settings in NVS
// ---------------------------------------------------------------------------
void loadSettings() {
  memset(&cfg, 0, sizeof cfg);
  cfg.showSec = QR_DEF_SHOW_SEC;
  if (!prefs.begin("upiqr", true)) return;
  prefs.getString("upi", cfg.upi, sizeof cfg.upi);
  prefs.getString("name", cfg.name, sizeof cfg.name);
  prefs.getString("mob", cfg.mobile, sizeof cfg.mobile);
  prefs.getString("note", cfg.note, sizeof cfg.note);
  cfg.showSec = prefs.getUChar("show", QR_DEF_SHOW_SEC);
  cfg.pinSet = prefs.getBool("pinset", false);
  if (cfg.pinSet) {
    prefs.getBytes("salt", cfg.pinSalt, sizeof cfg.pinSalt);
    prefs.getBytes("hash", cfg.pinHash, sizeof cfg.pinHash);
  }
  cfg.pukSet = cfg.pinSet && prefs.getBool("pukset", false);
  if (cfg.pukSet) {
    const size_t saltLen = prefs.getBytes("puksalt", cfg.pukSalt, sizeof cfg.pukSalt);
    const size_t hashLen = prefs.getBytes("pukhash", cfg.pukHash, sizeof cfg.pukHash);
    if (saltLen != sizeof cfg.pukSalt || hashLen != sizeof cfg.pukHash) {
      cfg.pukSet = false;
      memset(cfg.pukSalt, 0, sizeof cfg.pukSalt);
      memset(cfg.pukHash, 0, sizeof cfg.pukHash);
    }
  }
  prefs.end();

  if (cfg.showSec < 5 || cfg.showSec > 300) cfg.showSec = QR_DEF_SHOW_SEC;
  if (cfg.upi[0] && !qr::isValidUpi(cfg.upi)) cfg.upi[0] = 0;
  if (cfg.mobile[0] && !qr::isValidMobile(cfg.mobile)) cfg.mobile[0] = 0;
  if (!qr::isPlainText(cfg.name, sizeof cfg.name - 1, true)) cfg.name[0] = 0;
  if (!qr::isPlainText(cfg.note, sizeof cfg.note - 1, true)) cfg.note[0] = 0;
}

void saveSettings() {
  prefs.begin("upiqr", false);
  prefs.putString("upi", cfg.upi);
  prefs.putString("name", cfg.name);
  prefs.putString("mob", cfg.mobile);
  prefs.putString("note", cfg.note);
  prefs.putUChar("show", cfg.showSec);
  prefs.end();
}

// ---------------------------------------------------------------------------
// Owner PIN
// ---------------------------------------------------------------------------
static void hashPin(const char *pin, const uint8_t salt[16], uint8_t out[32]) {
  uint8_t buf[24];
  size_t n = strlen(pin);
  if (n > 8) n = 8;
  memcpy(buf, salt, 16);
  memcpy(buf + 16, pin, n);
  sha256Hash(buf, 16 + n, out);
  for (int i = 1; i < QR_PIN_HASH_ROUNDS; ++i) sha256Hash(out, 32, out);
}

static uint32_t generatePukNumber() {
  // Rejection sampling avoids modulo bias over the 90,000,000 valid codes.
  constexpr uint64_t RANGE = 90000000ULL;
  constexpr uint64_t LIMIT = (0x100000000ULL / RANGE) * RANGE;
  uint32_t r;
  do { r = esp_random(); } while (static_cast<uint64_t>(r) >= LIMIT);
  return 10000000UL + static_cast<uint32_t>(static_cast<uint64_t>(r) % RANGE);
}

bool storePin(const char *pin, char outPuk[9]) {
  char puk[9];
  snprintf(puk, sizeof puk, "%08lu", static_cast<unsigned long>(generatePukNumber()));

  uint8_t pinSalt[16], pinHash[32], pukSalt[16], pukHash[32];
  esp_fill_random(pinSalt, sizeof pinSalt);
  hashPin(pin, pinSalt, pinHash);
  esp_fill_random(pukSalt, sizeof pukSalt);
  hashPin(puk, pukSalt, pukHash);

  const bool hadPin = cfg.pinSet;
  const bool hadPuk = cfg.pukSet;
  uint8_t oldPinSalt[16], oldPinHash[32], oldPukSalt[16], oldPukHash[32];
  memcpy(oldPinSalt, cfg.pinSalt, sizeof oldPinSalt);
  memcpy(oldPinHash, cfg.pinHash, sizeof oldPinHash);
  memcpy(oldPukSalt, cfg.pukSalt, sizeof oldPukSalt);
  memcpy(oldPukHash, cfg.pukHash, sizeof oldPukHash);

  prefs.begin("upiqr", false);
  bool ok = prefs.putBytes("salt", pinSalt, sizeof pinSalt) == sizeof pinSalt &&
            prefs.putBytes("hash", pinHash, sizeof pinHash) == sizeof pinHash &&
            prefs.putBool("pinset", true) == 1 &&
            prefs.putBytes("puksalt", pukSalt, sizeof pukSalt) == sizeof pukSalt &&
            prefs.putBytes("pukhash", pukHash, sizeof pukHash) == sizeof pukHash &&
            prefs.putBool("pukset", true) == 1;
  if (!ok) {
    // Put the previous credentials back rather than leave a half-written PIN.
    if (hadPin) {
      prefs.putBytes("salt", oldPinSalt, sizeof oldPinSalt);
      prefs.putBytes("hash", oldPinHash, sizeof oldPinHash);
    } else {
      prefs.remove("salt");
      prefs.remove("hash");
    }
    if (hadPuk) {
      prefs.putBytes("puksalt", oldPukSalt, sizeof oldPukSalt);
      prefs.putBytes("pukhash", oldPukHash, sizeof oldPukHash);
    } else {
      prefs.remove("puksalt");
      prefs.remove("pukhash");
    }
    prefs.putBool("pinset", hadPin);
    prefs.putBool("pukset", hadPuk);
  }
  prefs.end();

  if (ok) {
    memcpy(cfg.pinSalt, pinSalt, sizeof cfg.pinSalt);
    memcpy(cfg.pinHash, pinHash, sizeof cfg.pinHash);
    memcpy(cfg.pukSalt, pukSalt, sizeof cfg.pukSalt);
    memcpy(cfg.pukHash, pukHash, sizeof cfg.pukHash);
    cfg.pinSet = true;
    cfg.pukSet = true;
    copyStr(outPuk, 9, puk);
  }
  memset(puk, 0, sizeof puk);
  memset(pinSalt, 0, sizeof pinSalt);
  memset(pinHash, 0, sizeof pinHash);
  memset(pukSalt, 0, sizeof pukSalt);
  memset(pukHash, 0, sizeof pukHash);
  return ok;
}

static bool checkPuk(const char *puk) {
  if (!cfg.pinSet || !cfg.pukSet || strlen(puk) != 8) return false;
  for (const char *p = puk; *p; ++p) if (!isdigit(static_cast<unsigned char>(*p))) return false;
  uint8_t h[32];
  uint8_t diff = 0;
  hashPin(puk, cfg.pukSalt, h);
  for (int i = 0; i < 32; ++i) diff |= static_cast<uint8_t>(h[i] ^ cfg.pukHash[i]);
  memset(h, 0, sizeof h);
  return diff == 0;
}

static bool pinAttemptsLocked() {
  return pinLockUntil && static_cast<int32_t>(pinLockUntil - millis()) > 0;
}

void reply(const char *fmt, ...);

static void reportWrongPuk() {
  if (++pinFails >= QR_PIN_MAX_TRIES) {
    pinFails = 0;
    pinLockUntil = millis() + QR_PIN_LOCK_MS;
    reply("ERR WRONG PUK - LOCKED %lus", static_cast<unsigned long>(QR_PIN_LOCK_MS / 1000));
  } else {
    reply("ERR WRONG PUK (%u tries left)", QR_PIN_MAX_TRIES - pinFails);
  }
}

bool checkPin(const char *pin) {
  if (!cfg.pinSet || !qr::isValidPin(pin)) return false;
  uint8_t h[32];
  uint8_t diff = 0;
  hashPin(pin, cfg.pinSalt, h);
  for (int i = 0; i < 32; ++i) diff |= static_cast<uint8_t>(h[i] ^ cfg.pinHash[i]);
  return diff == 0;
}

bool isAdmin() {
  Session &s = session;
  if (!s.admin) return false;
  if (s.connId != bleConnId || !bleSecure) return false;
  if (millis() - s.lastActive > QR_ADMIN_IDLE_MS) {
    s.admin = false;
    return false;
  }
  s.lastActive = millis();
  return true;
}

void loginSession() { session = {true, bleConnId, millis()}; }

bool isPinResetArmed() {
  return pinResetUntil && static_cast<int32_t>(pinResetUntil - millis()) > 0;
}

// ---------------------------------------------------------------------------
// Display
// ---------------------------------------------------------------------------
bool needsSetup() { return !cfg.upi[0] || !cfg.pinSet; }
Mode idleMode() { return needsSetup() ? M_SETUP : M_OFF; }

void setMode(Mode m, uint32_t ms = 0) {
  mode = m;
  modeUntil = ms ? millis() + ms : 0;
  dirty = true;
}

void showMessage(const char *t, uint32_t ms) {
  copyStr(msgText, sizeof msgText, t);
  setMode(M_MSG, ms);
}

void refreshIdle() {
  if (mode == M_OFF || mode == M_SETUP) setMode(idleMode());
}

void clearAmount() {
  amountPaise = 0;
  note[0] = 0;
  setMode(idleMode());
}

void panelWake() {
  if (panelOn) return;
  tft.sendCommand(0x11);
  delay(120);
  tft.sendCommand(0x29);
  if (QR_TFT_BL >= 0) digitalWrite(QR_TFT_BL, HIGH);
  panelOn = true;
  dirty = true;
}

void panelSleep() {
  if (!panelOn) return;
  tft.fillScreen(0x0000);
  tft.sendCommand(0x28);
  delay(20);
  tft.sendCommand(0x10);
  if (QR_TFT_BL >= 0) digitalWrite(QR_TFT_BL, LOW);
  panelOn = false;
}

static uint8_t fitSize(size_t chars, uint8_t maxSize, int16_t maxW) {
  for (uint8_t s = maxSize; s > 1; --s) {
    if (static_cast<int16_t>(chars * 6 * s) <= maxW) return s;
  }
  return 1;
}

static void drawText(const char *s, int16_t cx, int16_t y, uint8_t size, uint16_t fg,
                     uint16_t bg) {
  tft.setTextSize(size);
  tft.setTextColor(fg, bg);
  const int16_t x = cx - static_cast<int16_t>(strlen(s) * 3 * size);
  tft.setCursor(x < 0 ? 0 : x, y);
  tft.print(s);
}

// Centred text that shrinks, then truncates, instead of spilling off-screen.
static void drawFitted(const char *s, int16_t cx, int16_t y, uint8_t maxSize,
                       int16_t maxW, uint16_t fg, uint16_t bg) {
  const uint8_t size = fitSize(strlen(s), maxSize, maxW);
  const size_t maxChars = static_cast<size_t>(maxW / (6 * size));
  char buf[64];
  if (strlen(s) >= sizeof buf) s = "";
  copyStr(buf, sizeof buf, s);
  if (strlen(buf) > maxChars) buf[maxChars] = 0;
  drawText(buf, cx, y, size, fg, bg);
}

static void qrDrawCallback(esp_qrcode_handle_t qr) {
  const int n = esp_qrcode_get_size(qr);
  int scale = min((SCR_W - 28) / (n + 4), (MID_H - 16) / (n + 4));
  if (scale < 1) scale = 1;
  const int x0 = (SCR_W - n * scale) / 2;
  const int y0 = MID_Y + (MID_H - n * scale) / 2;
  tft.startWrite();
  for (int y = 0; y < n; ++y) {
    for (int x = 0; x < n; ++x) {
      if (esp_qrcode_get_module(qr, x, y)) {
        tft.writeFillRect(x0 + x * scale, y0 + y * scale, scale, scale, C_INK);
      }
    }
  }
  tft.endWrite();
}

void drawQrScreen() {
  tft.fillScreen(C_IVORY);

  tft.fillRect(0, 0, SCR_W, TOP_H, C_FOREST);
  const char *title = cfg.name[0] ? cfg.name : "PAY HERE";
  drawFitted(title, SCR_W / 2,
             (TOP_H - 8 * fitSize(strlen(title), 3, SCR_W - 12)) / 2, 3, SCR_W - 12,
             C_GOLD, C_FOREST);

  static char uri[300];
  qr::buildUpiUri(cfg.upi, cfg.name[0] ? cfg.name : cfg.upi, amountPaise, note, uri,
                  sizeof uri);
  Serial.printf("QR: %s\n", uri);

  esp_qrcode_config_t qc = ESP_QRCODE_CONFIG_DEFAULT();
  qc.display_func = qrDrawCallback;
  qc.max_qrcode_version = 15;
  qc.qrcode_ecc_level = ESP_QRCODE_ECC_MED;
  if (esp_qrcode_generate(&qc, uri) != ESP_OK) {
    drawText("QR ERROR", SCR_W / 2, MID_Y + 80, 2, C_ERR, C_IVORY);
  }

  tft.fillRect(0, BOT_Y, SCR_W, BOT_H, C_DEEP);
  if (cfg.mobile[0]) {
    drawText(cfg.mobile, SCR_W / 2, BOT_Y + 9, 2, C_CREAM, C_DEEP);
  } else {
    drawText("SCAN TO PAY", SCR_W / 2, BOT_Y + 12, 1, C_MUTED, C_DEEP);
  }

  char amt[24];
  qr::formatRupees(amountPaise, amt, sizeof amt);
  char amountPart[32];
  snprintf(amountPart, sizeof amountPart, "Rs %s", amt);
  drawFitted(amountPart, SCR_W / 2, BOT_Y + 36, 2, SCR_W - 16, C_GOLD, C_DEEP);
}

void drawPairCountdown() {
  char b[32];
  const int32_t left = static_cast<int32_t>(pairingUntil - millis()) / 1000;
  snprintf(b, sizeof b, "Time left: %2ld s ", static_cast<long>(left > 0 ? left : 0));
  drawText(b, SCR_W / 2, SCR_H - 34, 1, C_TEXT, C_IVORY);
}

void drawPairScreen() {
  tft.fillScreen(C_IVORY);
  tft.fillRect(0, 0, SCR_W, TOP_H, C_FOREST);
  drawText("PAIRING MODE", SCR_W / 2, 20, 2, C_CREAM, C_FOREST);
  drawFitted(deviceName, SCR_W / 2, 86, 2, SCR_W - 20, C_BRASS, C_IVORY);
  drawText("On your phone, tap Connect", SCR_W / 2, 128, 1, C_TEXT, C_IVORY);
  drawText("and enter this code", SCR_W / 2, 144, 1, C_TEXT, C_IVORY);
  char code[8];
  if (pairPasskey) {
    snprintf(code, sizeof code, "%06lu", static_cast<unsigned long>(pairPasskey));
  } else {
    strcpy(code, "------");
  }
  drawText(code, SCR_W / 2, 176, 5, pairPasskey ? C_BRASS : C_TEXT, C_IVORY);
  drawPairCountdown();
}

void drawSetupScreen() {
  tft.fillScreen(C_IVORY);
  tft.fillRect(0, 0, SCR_W, TOP_H, C_FOREST);
  drawText("SET UP THIS PANEL", SCR_W / 2, 20, 2, C_CREAM, C_FOREST);
  drawText("1. Hold the button 3 seconds", SCR_W / 2, 88, 1, C_TEXT, C_IVORY);
  drawText("2. Open the Bluetooth page", SCR_W / 2, 114, 1, C_TEXT, C_IVORY);
  drawText("3. Connect and enter the code", SCR_W / 2, 140, 1, C_TEXT, C_IVORY);
  drawText("4. Set a PIN and your UPI ID", SCR_W / 2, 166, 1, C_TEXT, C_IVORY);
  drawText(cfg.pinSet ? "PIN is set" : "No owner PIN yet", SCR_W / 2, 206, 1, C_MUTED,
           C_IVORY);
  drawFitted(deviceName, SCR_W / 2, 250, 2, SCR_W - 20, C_BRASS, C_IVORY);
  drawText(deviceUid, SCR_W / 2, 282, 1, C_MUTED, C_IVORY);
}

void drawMsgScreen() {
  tft.fillScreen(C_FOREST);
  drawFitted(msgText, SCR_W / 2, SCR_H / 2 - 24, 3, SCR_W - 24, C_GOLD, C_FOREST);
}

void render() {
  if (mode == M_OFF) {
    panelSleep();
    return;
  }
  panelWake();
  if (dirty) {
    dirty = false;
    needCountdown = false;
    if (mode == M_QR) drawQrScreen();
    else if (mode == M_PAIR) drawPairScreen();
    else if (mode == M_SETUP) drawSetupScreen();
    else if (mode == M_MSG) drawMsgScreen();
  } else if (needCountdown && mode == M_PAIR) {
    needCountdown = false;
    drawPairCountdown();
  }
}

// ---------------------------------------------------------------------------
// BLE notifications
// ---------------------------------------------------------------------------
NimBLECharacteristic *chrStatus = nullptr;

void bleSendLine(const char *line) {
  if (!bleConnected || !bleSecure || !chrStatus) return;
  char buf[QR_CMD_MAX_LEN + 64];
  size_t len = strlcpy(buf, line, sizeof buf - 1);
  if (len > sizeof buf - 2) len = sizeof buf - 2;
  buf[len++] = '\n';
  const size_t chunk = bleMtu > 3 ? bleMtu - 3 : 20;
  for (size_t off = 0; off < len; off += chunk) {
    chrStatus->notify(reinterpret_cast<const uint8_t *>(buf) + off,
                      min(chunk, len - off));
    delay(4);
  }
}

void reply(const char *fmt, ...) {
  char line[QR_CMD_MAX_LEN + 48];
  va_list ap;
  va_start(ap, fmt);
  vsnprintf(line, sizeof line, fmt, ap);
  va_end(ap);
  bleSendLine(line);
  if (!strncmp(line, "PUK=", 4) && strlen(line) == 12) {
    Serial.println("[BLE] PUK=[one-time code redacted]");
  } else {
    Serial.printf("[BLE] %s\n", line);
  }
}

static const char *modeName() {
  switch (mode) {
    case M_QR: return "qr";
    case M_PAIR: return "pair";
    case M_SETUP: return "setup";
    case M_MSG: return "msg";
    default: return "off";
  }
}

void sendAll() {
  reply("DEV=%s", deviceName);
  reply("HW=%s", deviceUid);
  reply("FW=%s", QR_FW_VERSION);
  reply("UPI=%s", cfg.upi);
  reply("NAME=%s", cfg.name);
  reply("MOB=%s", cfg.mobile);
  reply("NOTE=%s", cfg.note);
  reply("SHOW=%u", cfg.showSec);
  reply("PIN=%s", cfg.pinSet ? "SET" : "NOTSET");
  reply("PUK=%s", cfg.pukSet ? "SET" : "NOTSET");
  reply("PINRESET=%d", isPinResetArmed() ? 1 : 0);
  reply("ADMIN=%d", isAdmin() ? 1 : 0);
  reply("MODE=%s", modeName());
  char amt[24];
  qr::formatRupees(mode == M_QR ? amountPaise : 0, amt, sizeof amt);
  reply("AMT=%s", amt);
  if (pairingMode) {
    const int32_t left = static_cast<int32_t>(pairingUntil - millis()) / 1000;
    reply("PAIRSEC=%ld", static_cast<long>(left > 0 ? left : 0));
  } else {
    reply("PAIRSEC=0");
  }
  reply("OK GET");
}

// ---------------------------------------------------------------------------
// Pairing, PIN recovery and factory reset
// ---------------------------------------------------------------------------
void armPinReset() {
  if (!cfg.pinSet) {
    showMessage("NO PIN SET", 1800);
    return;
  }
  pinResetUntil = millis() + 30000UL;
  amountPaise = 0;
  note[0] = 0;
  showMessage("PIN RESET ARMED (30s)", 30000UL);
  bleSendLine("PINRESET=1");
  bleSendLine("EVT PIN_RESET_ARMED");
  Serial.println("PIN reset armed for 30 seconds");
}

void startPairing() {
  pairPasskey = 0;
  pairingUntil = millis() + QR_PAIR_WINDOW_MS;
  pairingMode = true;
  amountPaise = 0;
  note[0] = 0;
  if (bleConnected) {
    NimBLEDevice::getServer()->disconnect(bleConnHandle);
  } else {
    NimBLEDevice::startAdvertising();
  }
  setMode(M_PAIR);
  Serial.println("Pairing mode ON");
}

void endPairing() {
  if (!pairingMode) return;
  pairingMode = false;
  pairPasskey = 0;
  if (bleConnected && !bleSecure) {
    NimBLEDevice::getServer()->disconnect(bleConnHandle);
  }
  setMode(idleMode());
}

void factoryReset() {
  panelWake();
  tft.fillScreen(C_ERR);
  drawText("FACTORY RESET", SCR_W / 2, SCR_H / 2 - 8, 2, C_CREAM, C_ERR);
  prefs.begin("upiqr", false);
  prefs.clear();
  prefs.end();
  NimBLEDevice::deleteAllBonds();
  delay(1200);
  ESP.restart();
}

// ---------------------------------------------------------------------------
// BLE command protocol
// ---------------------------------------------------------------------------
static bool requireAdmin() {
  if (!cfg.pinSet) {
    reply("ERR SET PIN FIRST (SETPIN=xxxx)");
    return false;
  }
  if (!isAdmin()) {
    reply("ERR LOGIN REQUIRED");
    return false;
  }
  return true;
}

void handleCommand(char *line) {
  trim(line);
  if (!line[0]) return;
  char *val = strchr(line, '=');
  if (val) *val++ = 0;
  else val = line + strlen(line);
  trim(line);
  trim(val);
  toUpper(line);
  const char *key = line;

  // --- any bonded phone (cashier role) ---
  if (!strcmp(key, "GET")) {
    sendAll();
    return;
  }
  if (!strcmp(key, "HELP")) {
    reply("GET AMT= CLR NOTE= LOGIN= LOGOUT SETPIN= RESETPIN= DIAG");
    reply("UPI= NAME= MOB= SHOW= UNPAIR");
    reply("Amounts: 0 to 100000.00");
    return;
  }
  if (!strcmp(key, "AMT")) {
    if (!cfg.upi[0]) {
      reply("ERR SETUP FIRST");
      return;
    }
    if (pairingMode) {
      reply("ERR BUSY PAIRING");
      return;
    }
    uint32_t p;
    if (!qr::parseAmount(val, p)) {
      reply("ERR AMT: 0 to 100000.00");
      return;
    }
    if (p == 0) {
      clearAmount();
      reply("OK AMT=0.00");
      return;
    }
    amountPaise = p;
    setMode(M_QR, cfg.showSec * 1000UL);
    char a[24];
    qr::formatRupees(p, a, sizeof a);
    reply("OK AMT=%s", a);
    return;
  }
  if (!strcmp(key, "CLR")) {
    clearAmount();
    reply("OK AMT=0.00");
    return;
  }
  if (!strcmp(key, "NOTE")) {
    if (!qr::isPlainText(val, sizeof note - 1, true)) {
      reply("ERR NOTE: ASCII only, max %u chars", static_cast<unsigned>(sizeof note - 1));
      return;
    }
    copyStr(note, sizeof note, val);
    if (mode == M_QR) dirty = true;
    reply("OK NOTE=%s", note);
    return;
  }

  // --- owner login ---
  if (!strcmp(key, "LOGIN")) {
    if (!cfg.pinSet) {
      reply("ERR SET PIN FIRST (SETPIN=xxxx)");
      return;
    }
    if (pinAttemptsLocked()) {
      const uint32_t leftMs = pinLockUntil - millis();
      reply("ERR LOCKED %lus", static_cast<unsigned long>((leftMs + 999UL) / 1000UL));
      return;
    }
    if (checkPin(val)) {
      pinFails = 0;
      pinLockUntil = 0;
      loginSession();
      reply("OK LOGIN");
      return;
    }
    session.admin = false;
    if (++pinFails >= QR_PIN_MAX_TRIES) {
      pinFails = 0;
      pinLockUntil = millis() + QR_PIN_LOCK_MS;
      reply("ERR WRONG PIN - LOCKED %lus", static_cast<unsigned long>(QR_PIN_LOCK_MS / 1000));
    } else {
      reply("ERR WRONG PIN (%u tries left)", QR_PIN_MAX_TRIES - pinFails);
    }
    return;
  }
  if (!strcmp(key, "RESETPIN")) {
    if (!cfg.pinSet || !cfg.pukSet) {
      reply("ERR PUK NOT SET");
      return;
    }
    if (pinAttemptsLocked()) {
      const uint32_t leftMs = pinLockUntil - millis();
      reply("ERR WRONG PUK - LOCKED %lus", static_cast<unsigned long>((leftMs + 999UL) / 1000UL));
      return;
    }
    if (!checkPuk(val)) {
      reportWrongPuk();
      return;
    }

    // Consume the recovery credential and remove only PIN-related NVS keys.
    cfg.pinSet = false;
    cfg.pukSet = false;
    memset(cfg.pinSalt, 0, sizeof cfg.pinSalt);
    memset(cfg.pinHash, 0, sizeof cfg.pinHash);
    memset(cfg.pukSalt, 0, sizeof cfg.pukSalt);
    memset(cfg.pukHash, 0, sizeof cfg.pukHash);
    prefs.begin("upiqr", false);
    prefs.remove("salt");
    prefs.remove("hash");
    prefs.putBool("pinset", false);
    prefs.remove("puksalt");
    prefs.remove("pukhash");
    prefs.putBool("pukset", false);
    prefs.end();
    pinFails = 0;
    pinLockUntil = 0;
    session.admin = false;
    pinResetUntil = 0;
    amountPaise = 0;
    note[0] = 0;
    setMode(M_SETUP);
    reply("PIN=NOTSET");
    reply("PUK=NOTSET");
    reply("PINRESET=0");
    reply("ADMIN=0");
    reply("MODE=setup");
    reply("OK PIN RESET");
    return;
  }
  if (!strcmp(key, "LOGOUT")) {
    session.admin = false;
    reply("OK LOGOUT");
    return;
  }
  if (!strcmp(key, "SETPIN")) {
    if (cfg.pinSet && !isAdmin() && !isPinResetArmed()) {
      reply("ERR LOGIN REQUIRED OR ARM PIN RESET");
      return;
    }
    if (!qr::isValidPin(val)) {
      reply("ERR PIN: 4 to 8 digits");
      return;
    }
    char newPuk[9];
    if (!storePin(val, newPuk)) {
      reply("ERR STORAGE: PIN not saved");
      return;
    }
    pinResetUntil = 0;
    pinFails = 0;
    pinLockUntil = 0;
    loginSession();
    setMode(idleMode());
    reply("PUK=%s", newPuk);
    memset(newPuk, 0, sizeof newPuk);
    reply("OK PIN SET");
    return;
  }

  // --- owner only: payment profile ---
  if (!strcmp(key, "UPI")) {
    if (!requireAdmin()) return;
    toLower(val);
    if (!qr::isValidUpi(val)) {
      reply("ERR UPI: format name@bank");
      return;
    }
    copyStr(cfg.upi, sizeof cfg.upi, val);
    saveSettings();
    refreshIdle();
    reply("OK UPI=%s", cfg.upi);
    return;
  }
  if (!strcmp(key, "NAME")) {
    if (!requireAdmin()) return;
    if (!qr::isPlainText(val, sizeof cfg.name - 1, true)) {
      reply("ERR NAME: ASCII only, max %u chars", static_cast<unsigned>(sizeof cfg.name - 1));
      return;
    }
    copyStr(cfg.name, sizeof cfg.name, val);
    saveSettings();
    reply("OK NAME=%s", cfg.name);
    return;
  }
  if (!strcmp(key, "MOB")) {
    if (!requireAdmin()) return;
    if (val[0] && !qr::isValidMobile(val)) {
      reply("ERR MOB: 10 digits starting 6-9");
      return;
    }
    copyStr(cfg.mobile, sizeof cfg.mobile, val);
    saveSettings();
    reply("OK MOB=%s", cfg.mobile);
    return;
  }
  if (!strcmp(key, "SHOW")) {
    if (!requireAdmin()) return;
    const int s = atoi(val);
    if (!isdigit(static_cast<unsigned char>(val[0])) || s < 5 || s > 300) {
      reply("ERR SHOW: 5 to 300 seconds");
      return;
    }
    cfg.showSec = static_cast<uint8_t>(s);
    saveSettings();
    reply("OK SHOW=%d", s);
    return;
  }
  if (!strcmp(key, "UNPAIR")) {
    if (!requireAdmin()) return;
    reply("OK UNPAIR");
    NimBLEDevice::deleteAllBonds();
    evKick = true;
    return;
  }

  // --- diagnostics (no secrets) ---
  if (!strcmp(key, "DIAG")) {
    reply("DIAG FW=%s HW=%s", QR_FW_VERSION, deviceUid);
    reply("DIAG MODE=%s PIN=%s ADMIN=%d", modeName(), cfg.pinSet ? "SET" : "NOTSET",
          isAdmin() ? 1 : 0);
    reply("DIAG UP=%lus HEAP=%lu MTU=%u", static_cast<unsigned long>(millis() / 1000UL),
          static_cast<unsigned long>(ESP.getFreeHeap()), static_cast<unsigned>(bleMtu));
    reply("OK DIAG");
    return;
  }

  reply("ERR UNKNOWN %s (send HELP)", key);
}

void processText(char *text) {
  if (!bleSecure) return;
  char *save = nullptr;
  for (char *l = strtok_r(text, "\n", &save); l; l = strtok_r(nullptr, "\n", &save)) {
    handleCommand(l);
  }
}

// ---------------------------------------------------------------------------
// BLE callbacks
// ---------------------------------------------------------------------------
class ServerCallbacks : public NimBLEServerCallbacks {
  void onConnect(NimBLEServer *, NimBLEConnInfo &ci) override {
    bleConnHandle = ci.getConnHandle();
    bleConnId = bleConnId + 1;
    bleConnectedAt = millis();
    bleSecure = false;
    bleMtu = 23;
    pairedThisConn = false;
    bleConnected = true;
    evLink = true;
    NimBLEDevice::startSecurity(ci.getConnHandle());
  }

  void onDisconnect(NimBLEServer *, NimBLEConnInfo &, int) override {
    bleConnected = false;
    bleSecure = false;
    bleConnHandle = 0xFFFF;
    evLink = true;
  }

  void onMTUChange(uint16_t mtu, NimBLEConnInfo &) override { bleMtu = mtu; }

  uint32_t onPassKeyDisplay() override {
    const uint32_t key = esp_random() % 900000UL + 100000UL;
    pairedThisConn = true;
    if (pairingMode) {
      pairPasskey = key;
      evPasskey = true;
    } else {
      evKick = true;
    }
    return key;
  }

  void onAuthenticationComplete(NimBLEConnInfo &ci) override {
    if (!ci.isEncrypted() || !ci.isAuthenticated() || !ci.isBonded()) {
      evKick = true;
      return;
    }
    if (pairedThisConn && !pairingMode) {
      evKick = true;
      return;
    }
    bleSecure = true;
    evSendState = true;
    if (pairedThisConn) evPaired = true;
    evLink = true;
  }
};

class CmdCallbacks : public NimBLECharacteristicCallbacks {
  void onWrite(NimBLECharacteristic *c, NimBLEConnInfo &) override {
    CmdMsg m;
    NimBLEAttValue v = c->getValue();
    const size_t n = min(static_cast<size_t>(v.length()), static_cast<size_t>(QR_CMD_MAX_LEN));
    memcpy(m.text, v.data(), n);
    m.text[n] = 0;
    xQueueSend(cmdQueue, &m, 0);
  }
};

void bleBegin() {
  uint8_t mac[6];
  esp_read_mac(mac, ESP_MAC_BT);
  snprintf(deviceName, sizeof deviceName, "UPI-QR-%02X%02X%02X", mac[3], mac[4], mac[5]);
  esp_read_mac(mac, ESP_MAC_WIFI_STA);
  snprintf(deviceUid, sizeof deviceUid, "%02X%02X%02X%02X%02X%02X", mac[0], mac[1],
           mac[2], mac[3], mac[4], mac[5]);

  NimBLEDevice::init(deviceName);
  NimBLEDevice::setMTU(185);
  NimBLEDevice::setSecurityAuth(true, true, true);
  NimBLEDevice::setSecurityIOCap(BLE_HS_IO_DISPLAY_ONLY);

  NimBLEServer *server = NimBLEDevice::createServer();
  server->setCallbacks(new ServerCallbacks());
  server->advertiseOnDisconnect(true);

  NimBLEService *svc = server->createService(SVC_UUID);
  NimBLECharacteristic *cmd = svc->createCharacteristic(
      CMD_UUID, NIMBLE_PROPERTY::WRITE | NIMBLE_PROPERTY::WRITE_ENC |
                    NIMBLE_PROPERTY::WRITE_AUTHEN);
  cmd->setCallbacks(new CmdCallbacks());
  chrStatus = svc->createCharacteristic(
      STATUS_UUID, NIMBLE_PROPERTY::READ | NIMBLE_PROPERTY::READ_ENC |
                       NIMBLE_PROPERTY::READ_AUTHEN | NIMBLE_PROPERTY::NOTIFY);

  NimBLEAdvertising *adv = NimBLEDevice::getAdvertising();
  adv->enableScanResponse(true);
  adv->setName(deviceName);
  adv->addServiceUUID(SVC_UUID);
  adv->start();
}

void bleService() {
  if (evKick) {
    evKick = false;
    if (bleConnected) {
      NimBLEDevice::getServer()->disconnect(bleConnHandle);
      Serial.println("BLE: unauthorised phone disconnected");
    }
  }
  if (evPasskey) {
    evPasskey = false;
    dirty = true;
  }
  if (evPaired) {
    evPaired = false;
    pairingMode = false;
    pairPasskey = 0;
    showMessage("PHONE PAIRED", 2500);
  }
  if (evLink) {
    evLink = false;
    if (!bleConnected) session.admin = false;
  }
  if (evSendState && bleConnected && bleSecure) {
    evSendState = false;
    // A bonded phone reconnecting cancels an open pairing window.
    if (pairingMode) {
      pairingMode = false;
      pairPasskey = 0;
    }
    delay(150);
    sendAll();
  }
  const uint32_t guard = pairingMode ? QR_PAIR_WINDOW_MS : QR_SECURE_GUARD_MS;
  if (bleConnected && !bleSecure && millis() - bleConnectedAt > guard) {
    bleConnectedAt = millis();
    NimBLEDevice::getServer()->disconnect(bleConnHandle);
  }
}

// ---------------------------------------------------------------------------
// Inputs and timers
// ---------------------------------------------------------------------------
void serviceButton() {
  static bool down = false;
  static uint32_t t0 = 0;
  static uint8_t stage = 0;
  const bool pressed = digitalRead(QR_BTN_PIN) == LOW;
  const uint32_t now = millis();
  if (pressed && !down) {
    down = true;
    t0 = now;
    stage = 0;
  } else if (pressed && down) {
    const uint32_t held = now - t0;
    if (stage < 1 && held >= QR_HOLD_PAIR_MS) {
      stage = 1;
      showMessage("RELEASE: PAIR", 0);
    }
    if (stage < 2 && held >= QR_HOLD_PIN_RESET_MS) {
      stage = 2;
      showMessage("RELEASE: PIN RESET", 0);
    }
    if (stage < 3 && held >= QR_HOLD_RESET_MS) {
      stage = 3;
      showMessage("RELEASE: RESET", 0);
    }
  } else if (!pressed && down) {
    down = false;
    if (now - t0 < 50) return;
    if (stage == 3) {
      factoryReset();
    } else if (stage == 2) {
      armPinReset();
    } else if (stage == 1) {
      startPairing();
    } else if (pairingMode) {
      endPairing();
    } else if (mode == M_MSG) {
      setMode(idleMode());
    } else if (mode == M_QR) {
      clearAmount();
      bleSendLine("EVT CLEARED");
    } else {
      char info[40];
      snprintf(info, sizeof info, "%s  FW %s", deviceName, QR_FW_VERSION);
      showMessage(info, 2500);
    }
  }
}

void serviceTouch() {
#if QR_ENABLE_TOUCH
  static bool wasTouched = false;
  static bool resetTouchTriggered = false;
  static uint32_t touchStartedAt = 0;
  const bool touched = ts.touched();
  const uint32_t now = millis();
  if (!touched) {
    wasTouched = false;
    resetTouchTriggered = false;
    touchStartedAt = 0;
    return;
  }

  if (!wasTouched) {
    wasTouched = true;
    touchStartedAt = now;
    resetTouchTriggered = false;
    // Any tap on a live payment QR dismisses it. That tap must not turn into
    // a PIN-reset hold once the screen returns to idle.
    if (mode == M_QR) {
      clearAmount();
      bleSendLine("EVT CLEARED");
      resetTouchTriggered = true;
    }
  }
  if (!resetTouchTriggered && (mode == M_OFF || mode == M_SETUP) &&
      now - touchStartedAt >= QR_HOLD_PIN_RESET_MS) {
    resetTouchTriggered = true;
    armPinReset();
  }
#endif
}

void serviceTimers() {
  const uint32_t now = millis();
  if (modeUntil && static_cast<int32_t>(modeUntil - now) <= 0) {
    modeUntil = 0;
    if (mode == M_QR) {
      clearAmount();
      bleSendLine("EVT SCREEN_OFF");
    } else if (mode == M_MSG) {
      setMode(pairingMode ? M_PAIR : idleMode());
    }
  }
  if (pinResetUntil && static_cast<int32_t>(pinResetUntil - now) <= 0) {
    pinResetUntil = 0;
    amountPaise = 0;
    note[0] = 0;
    setMode(idleMode());
    bleSendLine("PINRESET=0");
  }
  if (pairingMode) {
    if (static_cast<int32_t>(pairingUntil - now) <= 0) {
      endPairing();
    } else {
      static uint32_t lastTick = 0;
      if (now - lastTick >= 1000) {
        lastTick = now;
        needCountdown = true;
      }
    }
  }
}

// ---------------------------------------------------------------------------
// Setup / loop
// ---------------------------------------------------------------------------
void setup() {
  Serial.begin(115200);
  delay(200);
  pinMode(QR_BTN_PIN, INPUT_PULLUP);
  if (QR_TFT_BL >= 0) {
    pinMode(QR_TFT_BL, OUTPUT);
    digitalWrite(QR_TFT_BL, HIGH);
  }

  SPI.begin(QR_SPI_SCK, QR_SPI_MISO, QR_SPI_MOSI, QR_TFT_CS);
  tft.begin(QR_TFT_SPI_HZ);
  tft.setRotation(QR_TFT_ROTATION);
  tft.cp437(true);
#if QR_ENABLE_TOUCH
  ts.begin();
  ts.setRotation(QR_TFT_ROTATION);
  pinMode(QR_TOUCH_IRQ, INPUT_PULLUP);  // keep a missing controller from floating low
  // The touch library calls SPI.begin() with the core defaults. Re-apply the
  // configured bus so custom QR_SPI_* pins keep working.
  SPI.begin(QR_SPI_SCK, QR_SPI_MISO, QR_SPI_MOSI, QR_TFT_CS);
#endif

  loadSettings();
  cmdQueue = xQueueCreate(8, sizeof(CmdMsg));
  bleBegin();

  setCpuFrequencyMhz(80);
#if QR_ENABLE_WDT
#if defined(ESP_IDF_VERSION_MAJOR) && ESP_IDF_VERSION_MAJOR >= 5
  esp_task_wdt_config_t wdtCfg = {};
  wdtCfg.timeout_ms = 45000;
  wdtCfg.idle_core_mask = 0;
  wdtCfg.trigger_panic = true;
  if (esp_task_wdt_init(&wdtCfg) == ESP_OK) esp_task_wdt_add(NULL);
#else
  if (esp_task_wdt_init(45, true) == ESP_OK) esp_task_wdt_add(NULL);
#endif
#endif

  setMode(idleMode());
  Serial.printf("\nQR Control Panel ready | fw=%s hw=%s\n", QR_FW_VERSION, deviceUid);
}

void loop() {
  esp_task_wdt_reset();
  serviceButton();
  serviceTouch();
  bleService();

  CmdMsg m;
  while (xQueueReceive(cmdQueue, &m, 0) == pdTRUE) processText(m.text);

  serviceTimers();
  render();
  esp_task_wdt_reset();
  delay(5);
}
