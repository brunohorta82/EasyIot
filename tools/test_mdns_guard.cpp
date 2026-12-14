// Host test for include/MdnsGuard.h: when the mDNS responder may update, must
// stop, and may be rebuilt.
#include "MdnsGuard.h"
#include <cstdio>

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
} // namespace

int main()
{
  using namespace mdnsguard;

  // A link needs Wi-Fi and an address.
  expect(linkUp(true, true), "connected with an IP is a link");
  expect(!linkUp(true, false), "connected without an IP is not a link");
  expect(!linkUp(false, true), "an IP without Wi-Fi is not a link");
  expect(!linkUp(false, false), "nothing is not a link");

  // update() only for a started responder on a live link.
  expect(shouldUpdate(true, true), "running on a link updates");
  expect(!shouldUpdate(true, false), "running without a link does not update");
  expect(!shouldUpdate(false, true), "never started does not update");
  expect(!shouldUpdate(false, false), "never started, no link: no update");

  // A running responder with no link is stopped; nothing else is.
  expect(shouldStop(true, false), "running without a link stops");
  expect(!shouldStop(true, true), "running on a link stays");
  expect(!shouldStop(false, false), "already stopped stays stopped");
  expect(!shouldStop(false, true), "not started stays not started");
  // update and stop never both apply.
  for (int r = 0; r < 2; r++)
    for (int l = 0; l < 2; l++)
      expect(!(shouldUpdate(r, l) && shouldStop(r, l)), "update and stop are exclusive");

  // The first rebuild after boot is immediate, then at most one per interval.
  expect(refreshDue(false, 0, 0), "first rebuild at millis 0");
  expect(refreshDue(false, 1234, 0), "first rebuild whenever");
  expect(!refreshDue(true, 5000, 0), "5 s after a rebuild: too soon");
  expect(!refreshDue(true, MIN_REFRESH_MS - 1, 0), "one ms short: too soon");
  expect(refreshDue(true, MIN_REFRESH_MS, 0), "exactly the interval: due");
  expect(refreshDue(true, 60000, 1000), "long after: due");
  // millis() wraps every 49.7 days.
  expect(!refreshDue(true, 3000, 0xFFFFFFFFu - 2000u), "5 s across the wrap: too soon");
  expect(refreshDue(true, 9000, 0xFFFFFFFFu - 2000u), "11 s across the wrap: due");

  if (failures == 0)
    std::printf("mdns guard: all checks passed\n");
  return failures == 0 ? 0 : 1;
}
