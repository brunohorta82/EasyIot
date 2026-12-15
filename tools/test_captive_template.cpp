// Host test for include/CaptiveTemplate.h, built by tools/test_captive_portal_v2.py.
#include "CaptiveTemplate.h"
#include "HtmlEscape.h"

#include <cstdio>
#include <string>

static int failures = 0;
#define CHECK(cond)                                                       \
  do                                                                      \
  {                                                                       \
    if (!(cond))                                                          \
    {                                                                     \
      std::fprintf(stderr, "%s:%d: CHECK(%s)\n", __FILE__, __LINE__, #cond); \
      failures++;                                                         \
    }                                                                     \
  } while (0)

static std::string drain(captive::TemplateStream<std::string> &t, size_t chunk)
{
  std::string out;
  uint8_t buf[64];
  for (;;)
  {
    size_t n = t.fill(buf, chunk);
    if (n == 0)
      break;
    CHECK(n <= chunk);
    out.append(reinterpret_cast<char *>(buf), n);
  }
  return out;
}

int main()
{
  const std::string tpl = "<b>{FL}</b>{x}{Ab}{NM}.local a{display:none}{SC}{ZZ}{N";
  for (size_t chunk = 1; chunk <= 64; chunk++)
  {
    captive::TemplateStream<std::string> t(tpl.data(), tpl.size());
    t.set("FL", "SP803E · Fita LED");
    std::string name;
    htmlEscapeAppend(name, "<img src=x onerror=alert(1)>");
    t.set("NM", name);
    t.set("SC", "");
    t.set("ZZ", "{NM}");
    const std::string out = drain(t, chunk);
    CHECK(out == "<b>SP803E · Fita LED</b>{x}{Ab}&lt;img src=x onerror=alert(1)&gt;.local a{display:none}{NM}{N");
  }
  return failures == 0 ? 0 : 1;
}
