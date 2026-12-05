#include "FeatureTopic.h"
#include <ctype.h>
#include <stdio.h>
#include <string.h>

FeatureTopic::FeatureTopic(const char *prefix, const char *chipId, const char *family,
                           const char *uniqueId, const char *suffix)
{
  text[0] = '\0';
  if (prefix == nullptr || prefix[0] == '\0')
    return;
  // The family goes in lower case, as the topics have always been published.
  char lower[24];
  size_t i = 0;
  for (; family != nullptr && family[i] != '\0' && i < sizeof(lower) - 1; i++)
    lower[i] = static_cast<char>(tolower(static_cast<unsigned char>(family[i])));
  lower[i] = '\0';
  snprintf(text, sizeof(text), "%s/%s/%s/%s/%s", prefix, chipId ? chipId : "", lower,
           uniqueId ? uniqueId : "", suffix ? suffix : "");
}
