// Host test for include/HtmlEscape.h, built by tools/test_html_escape.py.
#include "HtmlEscape.h"

#include <cstdio>
#include <string>

static int failures = 0;
static void expect(const char *in, const char *want)
{
  std::string out;
  htmlEscapeAppend(out, in);
  if (out != want)
  {
    std::fprintf(stderr, "escape(%s) = %s, want %s\n", in, out.c_str(), want);
    failures++;
  }
}

int main()
{
  expect("Casa", "Casa");
  expect("", "");
  expect("<img src=x onerror=alert(1)>", "&lt;img src=x onerror=alert(1)&gt;");
  expect("\"><script>alert(1)<" "/script>", "&quot;&gt;&lt;script&gt;alert(1)&lt;/script&gt;");
  expect("a'b&c", "a&#39;b&amp;c");
  expect("{r}{i}", "{r}{i}");
  expect("Caf\xc3\xa9 \xe2\x9c\x93", "Caf\xc3\xa9 \xe2\x9c\x93");
  std::string out = "x";
  htmlEscapeAppend(out, nullptr);
  if (out != "x")
    failures++;
  return failures == 0 ? 0 : 1;
}
