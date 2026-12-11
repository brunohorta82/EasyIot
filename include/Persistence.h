#pragma once

#include <ArduinoJson.h>
#include <FS.h>

/**
 * Write JSON without truncating the current known-good file first.
 *
 * The temporary file is fully written and size-checked before a same-filesystem
 * rename replaces the target. Both supported LittleFS implementations map that
 * rename to their atomic replacement operation.
 */
bool persistJsonAtomically(const char *targetPath, const char *temporaryPath,
                           JsonDocument &document);

/**
 * The same atomic replacement, for a file written piece by piece: a large
 * document need not exist in memory all at once. Pieces are JSON text the
 * caller pastes together ("{", ",") and values serialized straight to the
 * file. Every value's written size is checked against its measured size, and
 * a document that overflowed is refused, so a partial piece fails the whole
 * file. Until commit() succeeds the known-good target is never touched; a
 * writer destroyed without committing removes its temporary file.
 */
class AtomicJsonWriter
{
public:
  AtomicJsonWriter(const char *targetPath, const char *temporaryPath);
  ~AtomicJsonWriter();
  AtomicJsonWriter(const AtomicJsonWriter &) = delete;
  AtomicJsonWriter &operator=(const AtomicJsonWriter &) = delete;

  bool begin();
  bool text(const char *json);
  bool value(JsonDocument &document);
  /** A value already parsed (a stored or restored feature), written as is. */
  bool value(JsonVariantConst value);
  bool commit();

private:
  const char *target;
  const char *temporary;
  File file;
  size_t expected = 0;
  bool ok = false;
  bool committed = false;
};

/** Apply a staged two-file recovery transaction before configuration is read. */
bool applyPendingRestore();
