#pragma once
// Streams the captive portal page (an HTML template kept in flash) with its
// {XX} tokens replaced, a chunk at a time.
//
// The v2 portal is ~21 KB of HTML. Building it in a String or an
// AsyncResponseStream would need that much contiguous heap, which a
// fragmented ESP8266 does not have (the 4 KB stream already failed there,
// 9.248). Instead the web server pulls it through a chunked response: each
// call copies at most maxLen bytes from flash, substituting a token's value
// when it reaches one, and remembers where it stopped, also in the middle of
// a value.
//
// A token is '{', two capital letters, '}'. Only the tokens set() names are
// replaced; anything else (CSS and JS braces) is copied as it is. Values are
// written as given: the caller escapes untrusted text (HtmlEscape.h).
//
// Header-only and templated on the string type, so tools/test_captive_template.cpp
// runs it on the host with std::string; the firmware uses Arduino String.
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#if defined(ARDUINO)
#include <pgmspace.h>
#define CAPTIVE_TEMPLATE_READ(p) static_cast<char>(pgm_read_byte(p))
#else
#define CAPTIVE_TEMPLATE_READ(p) (*(p))
#endif

namespace captive
{
template <typename Str, size_t MaxTokens = 12>
class TemplateStream
{
public:
  TemplateStream(const char *tpl, size_t len) : tpl_(tpl), len_(len) {}

  // Values are stored here; set them all before the first fill().
  void set(const char name[2], const Str &value)
  {
    for (size_t i = 0; i < count_; i++)
    {
      if (names_[i][0] == name[0] && names_[i][1] == name[1])
      {
        values_[i] = value;
        return;
      }
    }
    if (count_ >= MaxTokens)
      return;
    names_[count_][0] = name[0];
    names_[count_][1] = name[1];
    values_[count_] = value;
    count_++;
  }

  // Copies up to maxLen bytes into out; 0 means the page has ended.
  size_t fill(uint8_t *out, size_t maxLen)
  {
    size_t n = 0;
    while (n < maxLen)
    {
      if (pending_ != nullptr)
      {
        size_t left = pendingLen_ - pendingOff_;
        size_t take = left < maxLen - n ? left : maxLen - n;
        memcpy(out + n, pending_ + pendingOff_, take);
        n += take;
        pendingOff_ += take;
        if (pendingOff_ >= pendingLen_)
          pending_ = nullptr;
        continue;
      }
      if (pos_ >= len_)
        break;
      const char c = CAPTIVE_TEMPLATE_READ(tpl_ + pos_);
      if (c == '{' && pos_ + 3 < len_ && CAPTIVE_TEMPLATE_READ(tpl_ + pos_ + 3) == '}')
      {
        const char a = CAPTIVE_TEMPLATE_READ(tpl_ + pos_ + 1);
        const char b = CAPTIVE_TEMPLATE_READ(tpl_ + pos_ + 2);
        const int index = find(a, b);
        if (index >= 0)
        {
          pos_ += 4;
          if (values_[index].length() > 0)
          {
            pending_ = values_[index].c_str();
            pendingLen_ = values_[index].length();
            pendingOff_ = 0;
          }
          continue;
        }
      }
      out[n++] = static_cast<uint8_t>(c);
      pos_++;
    }
    return n;
  }

private:
  int find(char a, char b) const
  {
    for (size_t i = 0; i < count_; i++)
      if (names_[i][0] == a && names_[i][1] == b)
        return static_cast<int>(i);
    return -1;
  }

  const char *tpl_;
  size_t len_;
  size_t pos_ = 0;
  char names_[MaxTokens][2] = {};
  Str values_[MaxTokens];
  size_t count_ = 0;
  const char *pending_ = nullptr;
  size_t pendingLen_ = 0;
  size_t pendingOff_ = 0;
};
} // namespace captive
