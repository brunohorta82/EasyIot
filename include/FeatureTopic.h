#pragma once
#include <stddef.h>

/**
 * One MQTT topic of a feature, built when it is needed instead of kept on the
 * feature. Each actuator used to carry four 128-byte topic buffers (local
 * state/set, CloudIO status/set) and each sensor two: half a kilobyte per
 * actuator that an ESP8266 cannot spare. Six virtual switches (which use none
 * of those topics) were enough to leave the web panel without the memory to
 * answer /config. Every caller only needs the text for the length of one
 * publish, subscribe or comparison, so a temporary on the stack does the job.
 */
struct FeatureTopic
{
  static constexpr size_t kCapacity = 128; // the size of the buffers it replaces
  char text[kCapacity];

  /** "<prefix>/<chip>/<family in lower case>/<id>/<suffix>". Empty when the
   *  prefix is: a CloudIO topic before the device has its cloud account. */
  FeatureTopic(const char *prefix, const char *chipId, const char *family,
               const char *uniqueId, const char *suffix);

  const char *c_str() const { return text; }
  operator const char *() const { return text; }
  bool empty() const { return text[0] == '\0'; }
};
