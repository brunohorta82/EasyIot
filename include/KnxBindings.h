#ifndef KNX_BINDINGS_H
#define KNX_BINDINGS_H

#include <stdint.h>

/**
 * The KNX group addresses one feature listens on, and binding them.
 *
 * A relay, light, cover or LED strip with KNX address a/l/m answers on three
 * group addresses: its own (a/l/m), its line (a/l/0) and its area (a/0/0), so a
 * KNX switch can drive one device, a line or a whole area. The callback that
 * receives the telegrams does the matching itself (actuatoresCallback); the
 * library only has to know which addresses to listen on.
 *
 * Every assignment takes one slot of esp-knx-ip's fixed table
 * (MAX_CALLBACK_ASSIGNMENTS, set in platformio.ini). Up to 9.256 the table had
 * 10 slots and three were spent per feature, repeats included, so the 4th KNX
 * feature found it full and was silently deaf. Now:
 *   - a feature asks only for its distinct addresses (a/l/0 with member 0 is
 *     one address, not two);
 *   - the library returns the existing slot when the same address is asked for
 *     again, so features on the same line or area share those slots;
 *   - the table holds kMaxFeatures features with three distinct addresses each;
 *   - a feature that still does not fit is reported (device log and panel)
 *     instead of failing in silence.
 *
 * Header-only and free of Arduino types: tools/test_knx_bindings.cpp builds it
 * on the host against the real library.
 */
namespace knxbind
{
  /** One output-capable pin per KNX feature on the board with the most of them
   *  (the classic ESP32 has 14) plus the LED strip, rounded up. */
  constexpr uint8_t kMaxFeatures = 16;
  /** Distinct group addresses of one feature: a/l/m, a/l/0, a/0/0. */
  constexpr uint8_t kAddressesPerFeature = 3;
  constexpr uint8_t kAssignments = kMaxFeatures * kAddressesPerFeature;

  struct GroupAddress
  {
    uint8_t area;
    uint8_t line;
    uint8_t member;
  };

  /** Fills `out` with the distinct addresses of a/l/m, most specific first,
   *  and returns how many there are (1 to 3). */
  inline uint8_t addressesOf(uint8_t area, uint8_t line, uint8_t member, GroupAddress out[kAddressesPerFeature])
  {
    uint8_t count = 0;
    const GroupAddress candidates[kAddressesPerFeature] = {{area, line, member}, {area, line, 0}, {area, 0, 0}};
    for (const GroupAddress &candidate : candidates)
    {
      bool repeated = false;
      for (uint8_t i = 0; i < count; ++i)
        repeated = repeated || (out[i].line == candidate.line && out[i].member == candidate.member);
      if (!repeated)
        out[count++] = candidate;
    }
    return count;
  }

  /** Binds every address of a/l/m through `assign`, which takes a GroupAddress
   *  and returns false when the library's table is full. Returns how many
   *  addresses could not be bound: 0 when the feature hears everything. */
  template <typename Assign>
  uint8_t bind(uint8_t area, uint8_t line, uint8_t member, Assign assign)
  {
    GroupAddress addresses[kAddressesPerFeature];
    const uint8_t count = addressesOf(area, line, member, addresses);
    uint8_t failed = 0;
    for (uint8_t i = 0; i < count; ++i)
      if (!assign(addresses[i]))
        failed++;
    return failed;
  }
} // namespace knxbind

#endif
