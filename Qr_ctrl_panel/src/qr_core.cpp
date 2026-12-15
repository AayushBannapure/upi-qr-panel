// SPDX-License-Identifier: MIT
#include "qr_core.h"

#include <ctype.h>
#include <stdio.h>
#include <string.h>

namespace qr {
namespace {

void append(char *buf, size_t cap, size_t &pos, const char *s) {
  while (*s && pos + 1 < cap) buf[pos++] = *s++;
  buf[pos] = 0;
}

void appendChar(char *buf, size_t cap, size_t &pos, char c) {
  if (pos + 1 < cap) buf[pos++] = c;
  buf[pos] = 0;
}

}  // namespace

bool isPlainText(const char *s, size_t maxLen, bool allowEmpty) {
  if (!s) return false;
  const size_t n = strlen(s);
  if (n > maxLen || (!allowEmpty && n == 0)) return false;
  for (const unsigned char *p = reinterpret_cast<const unsigned char *>(s); *p; ++p) {
    if (*p < 0x20 || *p > 0x7E) return false;
  }
  return true;
}

bool isValidUpi(const char *s) {
  if (!s) return false;
  const size_t n = strlen(s);
  const char *at = strchr(s, '@');
  if (n < 5 || n > 50 || !at || strchr(at + 1, '@')) return false;
  if (at - s < 2 || strlen(at + 1) < 2 || strlen(at + 1) > 30) return false;
  for (const char *p = s; p < at; ++p) {
    if (!isalnum(static_cast<unsigned char>(*p)) && !strchr("._-", *p)) return false;
  }
  for (const char *p = at + 1; *p; ++p) {
    if (!isalpha(static_cast<unsigned char>(*p))) return false;
  }
  return true;
}

bool isValidMobile(const char *s) {
  if (!s) return false;
  if (strlen(s) != 10 || s[0] < '6' || s[0] > '9') return false;
  for (const char *p = s; *p; ++p) {
    if (!isdigit(static_cast<unsigned char>(*p))) return false;
  }
  return true;
}

bool isValidPin(const char *s) {
  if (!s) return false;
  const size_t n = strlen(s);
  if (n < 4 || n > 8) return false;
  for (const char *p = s; *p; ++p) {
    if (!isdigit(static_cast<unsigned char>(*p))) return false;
  }
  return true;
}

bool parseAmount(const char *s, uint32_t &paise, uint32_t maxPaise) {
  paise = 0;
  if (!s || !*s) return false;
  uint32_t rupees = 0, frac = 0;
  int digits = 0, fracDigits = 0;
  bool dot = false;
  for (const char *p = s; *p; ++p) {
    if (*p == '.' && !dot) {
      dot = true;
      continue;
    }
    if (!isdigit(static_cast<unsigned char>(*p))) return false;
    if (dot) {
      if (++fracDigits > 2) return false;
      frac = frac * 10 + static_cast<uint32_t>(*p - '0');
    } else {
      if (++digits > 6) return false;
      rupees = rupees * 10 + static_cast<uint32_t>(*p - '0');
    }
  }
  if (!digits && !fracDigits) return false;
  if (fracDigits == 1) frac *= 10;
  const uint64_t total = static_cast<uint64_t>(rupees) * 100ULL + frac;
  if (total > maxPaise) return false;
  paise = static_cast<uint32_t>(total);
  return true;
}

void formatRupees(uint32_t amountPaise, char *out, size_t cap) {
  if (!out || cap == 0) return;
  char digits[12];
  snprintf(digits, sizeof digits, "%lu", static_cast<unsigned long>(amountPaise / 100));
  char grouped[24];
  size_t gi = 0;
  const int len = static_cast<int>(strlen(digits));
  for (int i = 0; i < len && gi + 1 < sizeof grouped; ++i) {
    grouped[gi++] = digits[i];
    const int left = len - 1 - i;
    if (left == 3 || (left > 3 && (left - 3) % 2 == 0)) grouped[gi++] = ',';
  }
  grouped[gi] = 0;
  snprintf(out, cap, "%s.%02lu", grouped,
           static_cast<unsigned long>(amountPaise % 100));
}

size_t percentEncode(const char *in, char *out, size_t cap) {
  if (!out || cap == 0) return 0;
  static const char hex[] = "0123456789ABCDEF";
  size_t pos = 0;
  if (!in) {
    out[0] = 0;
    return 0;
  }
  for (const unsigned char *p = reinterpret_cast<const unsigned char *>(in); *p; ++p) {
    const unsigned char c = *p;
    if (isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~') {
      if (pos + 1 >= cap) break;
      out[pos++] = static_cast<char>(c);
    } else {
      if (pos + 3 >= cap) break;
      out[pos++] = '%';
      out[pos++] = hex[c >> 4];
      out[pos++] = hex[c & 0x0F];
    }
  }
  out[pos] = 0;
  return pos;
}

void buildUpiUri(const char *upi, const char *name, uint32_t amountPaise,
                 const char *note, char *out, size_t cap) {
  if (!out || cap == 0) return;
  out[0] = 0;
  size_t pos = 0;
  append(out, cap, pos, "upi://pay?pa=");
  append(out, cap, pos, upi ? upi : "");
  append(out, cap, pos, "&pn=");
  char encoded[160];
  percentEncode((name && *name) ? name : (upi ? upi : ""), encoded, sizeof encoded);
  append(out, cap, pos, encoded);
  if (amountPaise) {
    char amount[24];
    snprintf(amount, sizeof amount, "&am=%lu.%02lu",
             static_cast<unsigned long>(amountPaise / 100),
             static_cast<unsigned long>(amountPaise % 100));
    append(out, cap, pos, amount);
  }
  append(out, cap, pos, "&cu=INR");
  if (note && *note) {
    append(out, cap, pos, "&tn=");
    percentEncode(note, encoded, sizeof encoded);
    append(out, cap, pos, encoded);
  }
}

}  // namespace qr
