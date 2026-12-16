// Host test for include/PanelAuth.h: when the web panel asks for a password,
// how old configuration files load, and what POST /config does to it.
#include "PanelAuth.h"
#include <cstdio>
#include <cstring>

namespace
{
int failures = 0;
const char *const HIDE = "******";

void expect(bool condition, const char *what)
{
  if (!condition)
  {
    std::printf("FAIL: %s\n", what);
    failures++;
  }
}

bool same(const char *a, const char *b) { return std::strcmp(a, b) == 0; }
} // namespace

int main()
{
  using namespace panelauth;

  // An empty password is an open panel, as on a Shelly.
  expect(!required(""), "no password: open");
  expect(!required(nullptr), "null password: open");
  expect(required("s3gredo"), "a password: protected");

  // Loading the file. No apiPassword (first boot, or a file from a board that
  // never changed it) and the old admin / xpto default both mean open.
  expect(same(fromStored(nullptr), ""), "no apiPassword in the file: open");
  expect(same(fromStored("xpto"), ""), "the legacy default xpto: open");
  expect(same(fromStored(""), ""), "an empty apiPassword: open");
  expect(same(fromStored("s3gredo"), "s3gredo"), "a password the user chose is kept");
  expect(same(fromStored("xpto2"), "xpto2"), "only the exact legacy default is dropped");
  expect(same(fromStored("XPTO"), "XPTO"), "the comparison is exact");
  expect(required(fromStored("s3gredo")), "a chosen password keeps the protection");
  expect(!required(fromStored("xpto")), "the legacy default does not");

  // POST /config with nothing about the panel: unchanged.
  expect(same(afterUpdate("s3gredo", false, false, nullptr, HIDE), "s3gredo"), "untouched stays protected");
  expect(same(afterUpdate("", false, false, nullptr, HIDE), ""), "untouched stays open");
  // The panel's mask means «unchanged».
  expect(same(afterUpdate("s3gredo", false, false, HIDE, HIDE), "s3gredo"), "the mask keeps the password");
  expect(same(afterUpdate("s3gredo", true, true, HIDE, HIDE), "s3gredo"), "apiAuth true with the mask keeps it");
  // Turning it off wins over anything else in the request.
  expect(same(afterUpdate("s3gredo", true, false, nullptr, HIDE), ""), "apiAuth false opens the panel");
  expect(same(afterUpdate("s3gredo", true, false, "outra", HIDE), ""), "apiAuth false ignores a password sent with it");
  // Turning it on, or changing it.
  expect(same(afterUpdate("", true, true, "nova", HIDE), "nova"), "apiAuth true with a password protects");
  expect(same(afterUpdate("s3gredo", true, true, "nova", HIDE), "nova"), "a new password replaces the old");
  expect(same(afterUpdate("", false, false, "nova", HIDE), "nova"), "an older client sending only apiPassword protects");
  expect(same(afterUpdate("s3gredo", false, false, "", HIDE), ""), "an empty apiPassword is no password");
  expect(same(afterUpdate("s3gredo", true, true, nullptr, HIDE), "s3gredo"), "apiAuth true alone keeps the password");

  // apiAuth true must leave something to ask for.
  expect(!updateAcceptable("", true, true, nullptr, HIDE), "protect with no password: refused");
  expect(!updateAcceptable("", true, true, "", HIDE), "protect with an empty password: refused");
  expect(!updateAcceptable("", true, true, HIDE, HIDE), "protect with only the mask: refused");
  expect(updateAcceptable("", true, true, "nova", HIDE), "protect with a password: accepted");
  expect(updateAcceptable("s3gredo", true, true, nullptr, HIDE), "already protected: accepted");
  expect(updateAcceptable("s3gredo", true, false, nullptr, HIDE), "turning it off: accepted");
  expect(updateAcceptable("", false, false, nullptr, HIDE), "nothing about the panel: accepted");
  // What is accepted always ends where it says.
  expect(required(afterUpdate("", true, true, "nova", HIDE)), "accepted protection is protection");

  if (failures)
    std::printf("%d failure(s)\n", failures);
  return failures ? 1 : 0;
}
