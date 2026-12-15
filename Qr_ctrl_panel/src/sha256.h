// SPDX-License-Identifier: MIT
//
// Small, dependency-free SHA-256 (FIPS 180-4).
//
// The PIN hash used to live on mbedTLS, but different Arduino cores expose
// mbedTLS headers differently (or not at all). A tiny local implementation
// keeps the firmware building on every ESP32 Arduino core and lets the same
// code run in the native unit tests.

#pragma once

#include <stddef.h>
#include <stdint.h>

// Computes SHA-256 of data[0..len) into out[32].
// Supports out == data (in-place hashing is used by the PIN stretch loop).
void sha256Hash(const uint8_t *data, size_t len, uint8_t out[32]);
