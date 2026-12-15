// SPDX-License-Identifier: MIT
//
// qr_core - pure, hardware-independent logic shared by the firmware and the
// native unit tests. Keep this file free of Arduino dependencies.
#pragma once

#include <stddef.h>
#include <stdint.h>

namespace qr {

// Largest amount accepted by the device: Rs 1,00,000.00.
constexpr uint32_t kMaxAmountPaise = 10000000UL;

bool isPlainText(const char *s, size_t maxLen, bool allowEmpty);

// UPI VPA: local-part@psp. Local part may contain letters, digits, '.', '_', '-'.
// The PSP handle is alphabetic (ybl, ibl, okhdfcbank, paytm, ...).
bool isValidUpi(const char *s);

// Indian mobile number: 10 digits and starts with 6-9.
bool isValidMobile(const char *s);

// Device owner PIN: 4 to 8 ASCII digits.
bool isValidPin(const char *s);

// "150", "150.5", "150.50" -> paise. Whole-number arithmetic only.
bool parseAmount(const char *s, uint32_t &paise,
                 uint32_t maxPaise = kMaxAmountPaise);

// 10000000 -> "1,00,000.00" using Indian digit grouping.
void formatRupees(uint32_t paise, char *out, size_t cap);

// RFC 3986 percent-encoding for URI query values. Returns characters written
// (excluding the terminating NUL). Always NUL terminates when cap > 0.
size_t percentEncode(const char *in, char *out, size_t cap);

// Builds the exact string encoded in the payment QR.
// upi://pay?pa=...&pn=...&am=...&cu=INR&tn=...
void buildUpiUri(const char *upi, const char *name, uint32_t amountPaise,
                 const char *note, char *out, size_t cap);

}  // namespace qr
