#ifdef ESP8266
#include "OtaImageCheck.h"
#include "OtaImage.h"
#include <Arduino.h>
#include <Updater.h>
#include <string.h>

namespace
{
  // The Updater feeds the image read back from flash, from its first byte, in
  // chunks of up to 128 bytes. Only the two headers are kept: 24 bytes of RAM.
  class HeaderCollector : public UpdaterHashClass
  {
  public:
    void begin() override
    {
      memset(boot, 0, sizeof(boot));
      memset(app, 0, sizeof(app));
      size = 0;
    }
    void add(const void *data, uint32_t len) override
    {
      const uint8_t *bytes = static_cast<const uint8_t *>(data);
      copyWindow(bytes, len, 0, boot);
      copyWindow(bytes, len, otaimage::APP_OFFSET, app);
      size += len;
    }
    void end() override {}
    // Nothing is signed: the verifier below never looks at a digest.
    int len() override { return 0; }
    const void *hash() override { return nullptr; }
    const unsigned char *oid() override { return nullptr; }

    otaimage::Verdict verdict() const { return otaimage::check(boot, app, size); }

  private:
    void copyWindow(const uint8_t *bytes, uint32_t len, uint32_t windowStart, uint8_t *window)
    {
      const uint32_t chunkStart = size;
      const uint32_t chunkEnd = size + len;
      const uint32_t windowEnd = windowStart + otaimage::HEADER_BYTES;
      const uint32_t from = chunkStart > windowStart ? chunkStart : windowStart;
      const uint32_t to = chunkEnd < windowEnd ? chunkEnd : windowEnd;
      for (uint32_t at = from; at < to; at++)
        window[at - windowStart] = bytes[at - chunkStart];
    }

    uint8_t boot[otaimage::HEADER_BYTES] = {};
    uint8_t app[otaimage::HEADER_BYTES] = {};
    uint32_t size = 0;
  };

  class ImageVerifier : public UpdaterVerifyClass
  {
  public:
    explicit ImageVerifier(HeaderCollector &headers) : headers(headers) {}
    // No signature bytes are expected at the end of the image.
    uint32_t length() override { return 0; }
    bool verify(UpdaterHashClass *, const void *, uint32_t) override
    {
      last = headers.verdict();
      return otaimage::accepted(last);
    }
    otaimage::Verdict lastVerdict() const { return last; }
    void reset() { last = otaimage::Verdict::OK; }

  private:
    HeaderCollector &headers;
    otaimage::Verdict last = otaimage::Verdict::OK;
  };

  HeaderCollector headerCollector;
  ImageVerifier imageVerifier(headerCollector);
} // namespace

void otaImageCheckInstall()
{
  imageVerifier.reset();
  Update.installSignature(&headerCollector, &imageVerifier);
}

bool otaImageCheckRefused()
{
  return !otaimage::accepted(imageVerifier.lastVerdict());
}

void otaImageCheckReason(char *out, size_t size)
{
  if (size == 0)
    return;
  PGM_P text;
  switch (imageVerifier.lastVerdict())
  {
  case otaimage::Verdict::OK:
  case otaimage::Verdict::COMPRESSED:
    out[0] = '\0';
    return;
  case otaimage::Verdict::OTHER_CHIP:
    text = PSTR("A imagem não é para ESP8266 (é de outro chip)");
    break;
  case otaimage::Verdict::TOO_LARGE:
    text = PSTR("A imagem é grande demais para um ESP8266");
    break;
  case otaimage::Verdict::TOO_SMALL:
  case otaimage::Verdict::NO_APPLICATION:
    text = PSTR("A imagem está incompleta ou não é para ESP8266");
    break;
  case otaimage::Verdict::NOT_FIRMWARE:
  default:
    text = PSTR("O ficheiro não é uma imagem de firmware");
    break;
  }
  strncpy_P(out, text, size - 1);
  out[size - 1] = '\0';
}
#endif
