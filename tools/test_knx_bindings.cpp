// Host test for include/KnxBindings.h against the real esp-knx-ip library (the
// commit platformio.ini pins), built with -D MAX_CALLBACK_ASSIGNMENTS as the
// firmware is. Up to 9.256 the table had 10 slots and every KNX feature took
// three, repeats included: the 4th feature was silently deaf.
#include <esp-knx-ip.h>
#include "KnxBindings.h"
#include <cstdio>

HostTelegram hostTelegram;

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

int calls = 0;
void countingCallback(message_t const &, void *) { calls++; }

// What the firmware does in Actuator::setup() (knxBindFeature).
uint8_t bindFeature(ESPKNXIP &lib, callback_id_t id, uint8_t area, uint8_t line, uint8_t member)
{
  return knxbind::bind(area, line, member, [&](const knxbind::GroupAddress &ga)
                       { return lib.callback_assign(id, ESPKNXIP::GA_to_address(ga.area, ga.line, ga.member)) != CALLBACK_ASSIGNMENT_ID_MAX; });
}

// A group write to a/l/m, as a KNX/IP router multicasts it.
void queueWrite(uint8_t area, uint8_t line, uint8_t member)
{
  const address_t to = ESPKNXIP::GA_to_address(area, line, member);
  const uint8_t telegram[] = {
      0x06, 0x10, 0x05, 0x30, 0x00, 0x11, // KNX/IP header, routing indication, 17 bytes
      0x29, 0x00,                         // L_Data.ind, no additional info
      0xBC, 0xE0,                         // control: standard frame; group destination
      0x11, 0x01,                         // source 1.1.1
      to.bytes.high, to.bytes.low,        // destination
      0x01, 0x00, 0x80 | 0x01};           // one byte, group value write, value 1
  memcpy(hostTelegram.bytes, telegram, sizeof(telegram));
  hostTelegram.length = sizeof(telegram);
}

void testAddressesOfOneFeature()
{
  knxbind::GroupAddress out[knxbind::kAddressesPerFeature];
  expect(knxbind::addressesOf(1, 2, 3, out) == 3, "a/l/m listens on a/l/m, a/l/0 and a/0/0");
  expect(out[0].member == 3 && out[1].line == 2 && out[1].member == 0 && out[2].line == 0 && out[2].member == 0,
         "most specific address first");
  expect(knxbind::addressesOf(1, 2, 0, out) == 2, "a/l/0 is one address, not two");
  expect(knxbind::addressesOf(1, 0, 0, out) == 1, "a/0/0 is one address, not three");
}

void testSlotSize()
{
  // 4 bytes a slot on the ESP8266 as on the host: the table costs
  // kAssignments * 4 bytes of static RAM.
  expect(sizeof(callback_assignment_t) == 4, "a binding slot is 4 bytes, not 6");
}

void testFourFeaturesOnDifferentAreas()
{
  ESPKNXIP lib;
  const callback_id_t id = lib.callback_register("Actuatores", countingCallback);
  for (uint8_t area = 1; area <= 4; ++area)
    expect(bindFeature(lib, id, area, 1, 1) == 0, "each of four features on its own area is bound");
  expect(lib.callback_assignments_used() == 12, "four features with distinct addresses use 12 slots");
}

void testDuplicatesShareASlot()
{
  ESPKNXIP lib;
  const callback_id_t id = lib.callback_register("Actuatores", countingCallback);
  // Six relays on line 1/1: one own address each plus the shared line and area.
  for (uint8_t member = 1; member <= 6; ++member)
    expect(bindFeature(lib, id, 1, 1, member) == 0, "a relay on a shared line is bound");
  expect(lib.callback_assignments_used() == 8, "six relays on one line use 6 + 2 slots, not 18");

  // The same address asked for again returns the same assignment.
  const address_t ga = ESPKNXIP::GA_to_address(1, 1, 1);
  const callback_assignment_id_t first = lib.callback_assign(id, ga);
  const callback_assignment_id_t again = lib.callback_assign(id, ga);
  expect(first != CALLBACK_ASSIGNMENT_ID_MAX && first == again, "a repeated assignment returns the existing slot");
  expect(lib.callback_assignments_used() == 8, "a repeated assignment takes no slot");

  // Setting the same feature up again (a restore, a template) costs nothing.
  expect(bindFeature(lib, id, 1, 1, 3) == 0 && lib.callback_assignments_used() == 8,
         "binding a feature twice takes no slot");

  // One telegram on the shared line reaches the callback once, not once per relay.
  calls = 0;
  queueWrite(1, 1, 0);
  lib.loop();
  expect(calls == 1, "a telegram to a shared line calls the callback once");
  calls = 0;
  queueWrite(1, 1, 4);
  lib.loop();
  expect(calls == 1, "a telegram to one relay calls the callback once");
  calls = 0;
  queueWrite(2, 1, 4);
  lib.loop();
  expect(calls == 0, "a telegram to an address nobody listens on calls nothing");
}

void testFullTableIsReported()
{
  ESPKNXIP lib;
  const callback_id_t id = lib.callback_register("Actuatores", countingCallback);
  expect(ESPKNXIP::callback_assignments_capacity() == knxbind::kAssignments,
         "the test builds the library with the firmware's table size");
  // The worst case: every feature on its own area and line, three slots each.
  for (uint8_t n = 0; n < knxbind::kMaxFeatures; ++n)
    expect(bindFeature(lib, id, (uint8_t)(1 + n), (uint8_t)(1 + n % 7), 1) == 0,
           "kMaxFeatures features with distinct areas are all bound");
  expect(lib.callback_assignments_used() == knxbind::kAssignments, "the table is exactly full");

  // One more: every address fails, and the caller is told how many.
  expect(bindFeature(lib, id, 30, 2, 9) == 3, "a feature that does not fit reports its three addresses");
  expect(lib.callback_assignments_used() == knxbind::kAssignments, "a refused feature changes nothing");
  // A feature that only needs addresses already bound still fits.
  expect(bindFeature(lib, id, 1, 1, 5) == 1, "only the address that is new fails");
  expect(bindFeature(lib, id, 1, 1, 0) == 0, "addresses already bound need no slot");

  // The features that were bound keep working.
  calls = 0;
  queueWrite(16, 2, 1);
  lib.loop();
  expect(calls == 1, "the last feature that fitted still hears its address");
}

void testFreedSlotIsReused()
{
  ESPKNXIP lib;
  const callback_id_t id = lib.callback_register("Actuatores", countingCallback);
  const callback_assignment_id_t a = lib.callback_assign(id, ESPKNXIP::GA_to_address(1, 1, 1));
  const callback_assignment_id_t b = lib.callback_assign(id, ESPKNXIP::GA_to_address(1, 1, 2));
  lib.callback_assign(id, ESPKNXIP::GA_to_address(1, 1, 3));
  lib.callback_unassign(b);
  expect(lib.callback_assignments_used() == 2, "an unassigned slot is free");
  // Up to now the library returned the callback id (0) here instead of the slot,
  // and callback_unassign checked the slot against the callbacks, not the
  // assignments, so it could not free slot 1 at all.
  const callback_assignment_id_t reused = lib.callback_assign(id, ESPKNXIP::GA_to_address(2, 1, 1));
  expect(reused == b, "a freed slot is reused and its own id returned");
  expect(reused != a, "the reused slot is not another assignment's");
  expect(lib.callback_assignments_used() == 3, "reusing a slot fills it");
}
} // namespace

int main()
{
  testSlotSize();
  testAddressesOfOneFeature();
  testFourFeaturesOnDifferentAreas();
  testDuplicatesShareASlot();
  testFullTableIsReported();
  testFreedSlotIsReused();
  if (failures)
    std::printf("%d failure(s)\n", failures);
  else
    std::printf("ok\n");
  return failures ? 1 : 0;
}
