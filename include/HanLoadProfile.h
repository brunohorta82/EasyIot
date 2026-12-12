#pragma once
#include <stdint.h>
#include <stdio.h>

/**
 * E-Redes load profile (diagrama de carga), from «EMI - HAN protocol
 * specification» DEF-C44-509 (E-Redes, ed. 2, Jul 2020), section 5.4.2.
 *
 * Register 0x0080 is fourteen measurement IDs. The first two are always the
 * clock and the AMR status; the rest name each column, and an unused column
 * is 0xFF. A column's width is the type of its ID: 3..19 are four bytes
 * (double-long), 20..48 are two (the "short" form). A meter whose first
 * column is 9 carries up to six 32-bit increments (import, export, four
 * reactive quadrants). One whose first column is 20 carries up to ten 16-bit
 * values (those six, then the average voltages). Reading either frame as four
 * fixed 32-bit numbers joins two 16-bit columns into one value.
 *
 * Function 0x44 asks for columns by index: 0 means every configured column,
 * 1..14 means "up to that index". The answer is the 12-byte clock, one AMR
 * byte, then the column values, most significant byte first, so the byte
 * count is odd.
 *
 * The two layouts are the ones nikito7's EasyHAN driver distinguishes
 * (han-dev, xdrv_100_han_v2.ino). No code was copied.
 */
namespace hanload
{
  constexpr uint8_t kColumns = 14;
  /** Six clock words, the AMR word, and twelve more: six 32-bit values, which
   *  is also enough for ten 16-bit ones. */
  constexpr uint8_t kProfileWords = 19;
  constexpr uint8_t kIdWords = 7;

  enum class Field : uint8_t
  {
    None = 0,
    Import,
    Export,
    ReactiveRi,
    ReactiveRc,
    ReactiveRiNeg,
    ReactiveRcNeg,
    Voltage,
    VoltageL1,
    VoltageL2,
    VoltageL3
  };

  /** Four bytes, two, or none when the ID is not a load-profile value. */
  inline uint8_t valueBytes(uint8_t id)
  {
    if (id >= 3 && id <= 19)
      return 4;
    if (id >= 20 && id <= 48)
      return 2;
    return 0;
  }

  /** The payload field of one measurement ID, or None for a column this
   *  reader does not publish (per-phase increments, power factor). None still
   *  has a width, so the next column stays aligned. */
  inline Field fieldOf(uint8_t id)
  {
    switch (id)
    {
    case 9:
    case 20:
      return Field::Import;
    case 10:
    case 24:
      return Field::Export;
    case 11:
    case 28:
      return Field::ReactiveRi;
    case 12:
    case 32:
      return Field::ReactiveRc;
    case 13:
    case 36:
      return Field::ReactiveRiNeg;
    case 14:
    case 40:
      return Field::ReactiveRcNeg;
    case 16:
    case 45:
      return Field::VoltageL1;
    case 17:
    case 46:
      return Field::VoltageL2;
    case 18:
    case 47:
      return Field::VoltageL3;
    case 19:
    case 48:
      return Field::Voltage;
    default:
      return Field::None;
    }
  }

  constexpr bool isVoltage(Field field)
  {
    return field == Field::Voltage || field == Field::VoltageL1 || field == Field::VoltageL2 ||
           field == Field::VoltageL3;
  }

  /** JSON key of a field this reader publishes. */
  inline const char *key(Field field)
  {
    switch (field)
    {
    case Field::Import:
      return "lpImport";
    case Field::Export:
      return "lpExport";
    case Field::ReactiveRi:
      return "lpReactiveRi";
    case Field::ReactiveRc:
      return "lpReactiveRc";
    case Field::ReactiveRiNeg:
      return "lpReactiveRiNeg";
    case Field::ReactiveRcNeg:
      return "lpReactiveRcNeg";
    case Field::Voltage:
      return "lpVoltage";
    case Field::VoltageL1:
      return "lpVoltageL1";
    case Field::VoltageL2:
      return "lpVoltageL2";
    case Field::VoltageL3:
      return "lpVoltageL3";
    default:
      return 0;
    }
  }

  /** What decode() took from one entry. `ids` is empty when the column map
   *  was never read. */
  struct Columns
  {
    char ids[64];
    uint8_t count;
    Field field[12];
    uint32_t value[12];
  };

  /** Split a 0x44 response into the words the reader stores.
   *
   *  `adu` is the whole frame (slave, function, byte count, data, CRC). The
   *  clock is twelve bytes, the AMR status is the single byte after it, and
   *  every value byte follows, so a full entry has an odd byte count. Walking
   *  `(count >> 1)` words stops one short of the last value; the extra word
   *  is taken only when both of its bytes are inside the data, never from the
   *  CRC, and never past `maxWords`. Returns how many words were written. */
  inline uint8_t unpackLastProfile(const uint8_t *adu, uint16_t aduSize, uint16_t *words, uint8_t maxWords)
  {
    if (adu == 0 || words == 0 || maxWords == 0 || aduSize < 5)
      return 0;
    const uint16_t lastData = static_cast<uint16_t>(aduSize - 3);
    uint16_t end = static_cast<uint16_t>(2u + adu[2]);
    if (end > lastData)
      end = lastData;
    if (end < 3)
      return 0;
    uint8_t limit = static_cast<uint8_t>((adu[2] >> 1) + 1u);
    if (limit > maxWords)
      limit = maxWords;
    uint8_t count = 0;
    for (uint8_t i = 0; i < limit; ++i)
    {
      if (i < 6)
      {
        const uint16_t lo = static_cast<uint16_t>(2u * i + 4u);
        if (lo > end)
          break;
        words[i] = static_cast<uint16_t>((adu[2u * i + 3u] << 8) | adu[lo]);
      }
      else if (i == 6)
      {
        const uint16_t at = static_cast<uint16_t>(2u * i + 3u);
        if (at > end)
          break;
        words[i] = adu[at];
      }
      else
      {
        const uint16_t lo = static_cast<uint16_t>(2u * i + 3u);
        if (lo > end)
          break;
        words[i] = static_cast<uint16_t>((adu[2u * i + 2u] << 8) | adu[lo]);
      }
      count = static_cast<uint8_t>(i + 1u);
    }
    return count;
  }

  /** The columns of one entry. `column` is the fourteen IDs from register
   *  0x0080, or null when that register has not been read: the values are
   *  then left out, because a 16-bit column read as 32-bit is not a reading.
   *  An ID this reader does not know ends the entry at the previous column. */
  inline void decode(const uint16_t *words, uint8_t wordCount, const uint8_t *column, Columns &out)
  {
    out.ids[0] = 0;
    out.count = 0;
    if (column == 0 || column[0] == 0 || words == 0)
      return;
    char *cursor = out.ids;
    char *const end = out.ids + sizeof(out.ids);
    for (uint8_t i = 0; i < kColumns; ++i)
    {
      if (column[i] == 0 || column[i] == 0xFF)
        break;
      const int wrote = snprintf(cursor, static_cast<size_t>(end - cursor), i == 0 ? "%u" : " %u",
                                static_cast<unsigned>(column[i]));
      if (wrote < 0 || cursor + wrote >= end)
        break;
      cursor += wrote;
    }
    bool seen[11] = {};
    uint8_t at = 7;
    for (uint8_t col = 2; col < kColumns; ++col)
    {
      const uint8_t id = column[col];
      if (id == 0 || id == 0xFF)
        break;
      const uint8_t bytes = valueBytes(id);
      if (bytes == 0)
        break;
      const uint8_t need = static_cast<uint8_t>(bytes / 2u);
      if (static_cast<uint8_t>(at + need) > wordCount)
        break;
      uint32_t value = words[at];
      if (need == 2)
        value = (static_cast<uint32_t>(words[at]) << 16) | words[at + 1];
      at = static_cast<uint8_t>(at + need);
      const Field field = fieldOf(id);
      const uint8_t slot = static_cast<uint8_t>(field);
      if (field == Field::None || slot >= 11 || seen[slot] || out.count >= 12)
        continue;
      seen[slot] = true;
      out.field[out.count] = field;
      out.value[out.count] = value;
      out.count++;
    }
  }
} // namespace hanload
