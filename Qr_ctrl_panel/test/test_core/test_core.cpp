#include <unity.h>

#include <string.h>

#include "../../src/qr_core.h"
#include "../../src/sha256.h"

using namespace qr;

void setUp() {}
void tearDown() {}

static void test_amount_parsing() {
  uint32_t p = 0;
  TEST_ASSERT_TRUE(parseAmount("150", p));
  TEST_ASSERT_EQUAL_UINT32(15000, p);
  TEST_ASSERT_TRUE(parseAmount("150.5", p));
  TEST_ASSERT_EQUAL_UINT32(15050, p);
  TEST_ASSERT_TRUE(parseAmount("150.50", p));
  TEST_ASSERT_EQUAL_UINT32(15050, p);
  TEST_ASSERT_TRUE(parseAmount(".5", p));
  TEST_ASSERT_EQUAL_UINT32(50, p);
  TEST_ASSERT_TRUE(parseAmount("0", p));
  TEST_ASSERT_EQUAL_UINT32(0, p);
  TEST_ASSERT_TRUE(parseAmount("100000.00", p));
  TEST_ASSERT_EQUAL_UINT32(10000000, p);

  TEST_ASSERT_FALSE(parseAmount("100000.01", p));
  TEST_ASSERT_FALSE(parseAmount("1.234", p));
  TEST_ASSERT_FALSE(parseAmount("abc", p));
  TEST_ASSERT_FALSE(parseAmount("", p));
  TEST_ASSERT_FALSE(parseAmount("1234567", p));
  TEST_ASSERT_FALSE(parseAmount("-1", p));
  TEST_ASSERT_FALSE(parseAmount("1..2", p));
}

static void test_rupee_formatting() {
  char out[24];
  formatRupees(0, out, sizeof out);
  TEST_ASSERT_EQUAL_STRING("0.00", out);
  formatRupees(100, out, sizeof out);
  TEST_ASSERT_EQUAL_STRING("1.00", out);
  formatRupees(123456, out, sizeof out);
  TEST_ASSERT_EQUAL_STRING("1,234.56", out);
  formatRupees(10000000, out, sizeof out);
  TEST_ASSERT_EQUAL_STRING("1,00,000.00", out);
  formatRupees(15050, out, sizeof out);
  TEST_ASSERT_EQUAL_STRING("150.50", out);
}

static void test_upi_validation() {
  TEST_ASSERT_TRUE(isValidUpi("shop@ybl"));
  TEST_ASSERT_TRUE(isValidUpi("shop.name-1_2@okhdfcbank"));
  TEST_ASSERT_TRUE(isValidUpi("9876543210@paytm"));
  TEST_ASSERT_FALSE(isValidUpi("shop"));
  TEST_ASSERT_FALSE(isValidUpi("@ybl"));
  TEST_ASSERT_FALSE(isValidUpi("shop@"));
  TEST_ASSERT_FALSE(isValidUpi("shop@ybl@extra"));
  TEST_ASSERT_FALSE(isValidUpi("shop@ybl1"));
  TEST_ASSERT_FALSE(isValidUpi("sh op@ybl"));
}

static void test_mobile_and_pin_validation() {
  TEST_ASSERT_TRUE(isValidMobile("9876543210"));
  TEST_ASSERT_FALSE(isValidMobile("5876543210"));
  TEST_ASSERT_FALSE(isValidMobile("987654321"));
  TEST_ASSERT_FALSE(isValidMobile("98765a3210"));

  TEST_ASSERT_TRUE(isValidPin("1234"));
  TEST_ASSERT_TRUE(isValidPin("12345678"));
  TEST_ASSERT_FALSE(isValidPin("123"));
  TEST_ASSERT_FALSE(isValidPin("123456789"));
  TEST_ASSERT_FALSE(isValidPin("12a4"));
}

static void test_uri_building() {
  char out[256];
  buildUpiUri("shop@ybl", "Ravi Tea Stall", 15050, "Order 42", out, sizeof out);
  TEST_ASSERT_EQUAL_STRING(
      "upi://pay?pa=shop@ybl&pn=Ravi%20Tea%20Stall&am=150.50&cu=INR&tn=Order%2042", out);
  buildUpiUri("shop@ybl", "", 0, "", out, sizeof out);
  TEST_ASSERT_EQUAL_STRING("upi://pay?pa=shop@ybl&pn=shop%40ybl&cu=INR", out);
}

static void test_percent_encoding() {
  char out[64];
  percentEncode("a b&c/d", out, sizeof out);
  TEST_ASSERT_EQUAL_STRING("a%20b%26c%2Fd", out);
}

static void toHex(const uint8_t digest[32], char out[65]) {
  static const char hex[] = "0123456789abcdef";
  for (int i = 0; i < 32; ++i) {
    out[i * 2] = hex[digest[i] >> 4];
    out[i * 2 + 1] = hex[digest[i] & 0x0F];
  }
  out[64] = 0;
}

static void test_sha256() {
  uint8_t digest[32];
  char hex[65];

  sha256Hash(reinterpret_cast<const uint8_t *>(""), 0, digest);
  toHex(digest, hex);
  TEST_ASSERT_EQUAL_STRING(
      "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855", hex);

  sha256Hash(reinterpret_cast<const uint8_t *>("abc"), 3, digest);
  toHex(digest, hex);
  TEST_ASSERT_EQUAL_STRING(
      "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad", hex);

  const char *twoBlocks = "abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq";
  sha256Hash(reinterpret_cast<const uint8_t *>(twoBlocks), strlen(twoBlocks), digest);
  toHex(digest, hex);
  TEST_ASSERT_EQUAL_STRING(
      "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1", hex);

  // In-place operation is required by the PIN stretch loop.
  memcpy(digest, "abc", 3);
  sha256Hash(digest, 3, digest);
  toHex(digest, hex);
  TEST_ASSERT_EQUAL_STRING(
      "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad", hex);
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_amount_parsing);
  RUN_TEST(test_rupee_formatting);
  RUN_TEST(test_upi_validation);
  RUN_TEST(test_mobile_and_pin_validation);
  RUN_TEST(test_uri_building);
  RUN_TEST(test_percent_encoding);
  RUN_TEST(test_sha256);
  return UNITY_END();
}
