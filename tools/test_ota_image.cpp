// Host test for include/OtaImage.h: which images an ESP8266 may be handed.
// The headers are the first bytes of the published 9.248 images.
#include "OtaImage.h"
#include <cstdio>
#include <cstring>

namespace
{
int failures = 0;

void expect(bool condition, const char *what)
{
  if (!condition)
  {
    std::printf("FAIL: %s\n", what);
    failures++;
  }
}

// ONOFRE_ESP8266_RELEASE_9.248.bin: eboot at 0x0000 (entry 0x4010f480) and the
// application at 0x1000 (entry 0x401000c0, first segment at 0x40201010).
const unsigned char kEsp8266Boot[] = {0xe9, 0x02, 0x03, 0x40, 0x80, 0xf4, 0x10, 0x40, 0x00, 0xf0, 0x10, 0x40};
const unsigned char kEsp8266App[] = {0xe9, 0x05, 0x03, 0x40, 0xc0, 0x00, 0x10, 0x40, 0x10, 0x10, 0x20, 0x40};
// ONOFRE_ESP32_RELEASE_9.248.bin: 0x30 reads as a 2 MB flash on an ESP8266,
// which is why the core's own check lets it through.
const unsigned char kEsp32[] = {0xe9, 0x05, 0x02, 0x30, 0x44, 0x3d, 0x08, 0x40, 0xee, 0x00, 0x00, 0x00};
// ONOFRE_ESP32-C3_RELEASE_9.248.bin and ONOFRE_ESP32-C6_RELEASE_9.248.bin.
const unsigned char kEsp32c3[] = {0xe9, 0x05, 0x02, 0x2f, 0x48, 0x27, 0x38, 0x40, 0xee, 0x00, 0x00, 0x00};
const unsigned char kEsp32c6[] = {0xe9, 0x05, 0x02, 0x30, 0x9a, 0x09, 0x80, 0x40, 0xee, 0x00, 0x00, 0x00};
const unsigned char kZero[otaimage::HEADER_BYTES] = {};

otaimage::Verdict run(const unsigned char *boot, const unsigned char *app, unsigned size)
{
  return otaimage::check(boot, app, size);
}
} // namespace

int main()
{
  using otaimage::Verdict;
  const unsigned size9248 = 810464;

  expect(run(kEsp8266Boot, kEsp8266App, size9248) == Verdict::OK, "ESP8266 9.248 image accepted");
  expect(otaimage::accepted(Verdict::OK), "OK is accepted");

  // Every ESP32-family image is refused on its first header, whatever follows.
  expect(run(kEsp32, kEsp8266App, 1893584) == Verdict::OTHER_CHIP, "ESP32 image refused");
  expect(run(kEsp32c3, kZero, 1500000) == Verdict::OTHER_CHIP, "ESP32-C3 image refused");
  expect(run(kEsp32c6, kZero, 1500000) == Verdict::OTHER_CHIP, "ESP32-C6 image refused");
  expect(!otaimage::accepted(Verdict::OTHER_CHIP), "OTHER_CHIP is refused");

  // Not an image at all.
  const unsigned char text[otaimage::HEADER_BYTES] = {'<', '!', 'D', 'O', 'C', 'T', 'Y', 'P', 'E', ' ', 'h', 't'};
  expect(run(text, kZero, 4096) == Verdict::NOT_FIRMWARE, "HTML refused");
  expect(run(kEsp8266Boot, kZero, 4) == Verdict::NOT_FIRMWARE, "four bytes refused");

  // eboot alone, or eboot followed by something that is not the application.
  expect(run(kEsp8266Boot, kZero, 0x1000) == Verdict::TOO_SMALL, "eboot alone refused");
  expect(run(kEsp8266Boot, kZero, size9248) == Verdict::NO_APPLICATION, "blank application refused");
  expect(run(kEsp8266Boot, kEsp32, size9248) == Verdict::NO_APPLICATION, "ESP32 application refused");

  // The ESP8266 maps only 1 MB of flash for code.
  expect(run(kEsp8266Boot, kEsp8266App, 0x100000) == Verdict::OK, "1 MB image accepted");
  expect(run(kEsp8266Boot, kEsp8266App, 0x100001) == Verdict::TOO_LARGE, "larger than 1 MB refused");

  // gzip: eboot inflates it, nothing to check here.
  const unsigned char gzip[otaimage::HEADER_BYTES] = {0x1f, 0x8b, 0x08};
  expect(run(gzip, kZero, 400000) == Verdict::COMPRESSED, "gzip passes");
  expect(otaimage::accepted(Verdict::COMPRESSED), "COMPRESSED is accepted");

  if (failures == 0)
    std::printf("ota image: all checks passed\n");
  return failures == 0 ? 0 : 1;
}
