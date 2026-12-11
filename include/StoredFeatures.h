#pragma once
// Stored features this firmware cannot run.
//
// A configuration can name a feature whose code is not in the running build:
// a sensor driver left out of this image, an actuator on a pin this board does
// not have, a group a newer firmware wrote. Such a feature is left out of the
// live graph (no pins, nothing started, nothing announced), and its stored
// text is written back on every save exactly as it was read, so the same file
// on a build that has the code runs it again with no change.
//
// Nothing here keeps those features in memory: they are read back from the
// file being replaced, one at a time, when the configuration is saved or
// listed. The ESP8266 cannot hold the file twice, and keeping them would cost
// static RAM it does not have.
//
// Plain C++ with no Arduino or ArduinoJson, so the host tests build it as is.

#include <stddef.h>

namespace storedfeatures
{

/** Walks a stored configuration one character at a time and says which
 *  characters belong to an element of its top-level "features" array. It never
 *  builds the document. Only object elements are reported; anything else in
 *  the array is skipped, as the loader skips it. */
class FeatureScanner
{
public:
  enum Step : unsigned char
  {
    OUTSIDE, // not part of a feature
    PART,    // part of a feature, more follows
    LAST     // the closing brace of a feature
  };

  Step feed(char c)
  {
    if (inString)
    {
      if (escaped)
        escaped = false;
      else if (c == '\\')
      {
        escaped = true;
        keyMatches = false; // a key with an escape in it is never "features"
      }
      else if (c == '"')
        endString();
      else if (readingKey)
        matchKey(c);
      return inElement ? PART : OUTSIDE;
    }
    if (c == '"')
    {
      inString = true;
      // A string at the root object's level where a key is due is a key.
      readingKey = depth == 1 && expectKey;
      expectKey = false;
      keyPos = 0;
      keyMatches = readingKey;
      return inElement ? PART : OUTSIDE;
    }
    if (c == ' ' || c == '\t' || c == '\r' || c == '\n')
      return inElement ? PART : OUTSIDE;

    // The first value after "features": must be the array.
    const bool featuresValue = valueIsFeatures;
    valueIsFeatures = false;

    if (c == '{' || c == '[')
    {
      if (depth == 2 && inFeatures && c == '{' && !inElement)
        inElement = true;
      if (depth < 255)
        depth++;
      if (depth == 1)
        expectKey = true;
      if (depth == 2 && c == '[' && featuresValue)
      {
        inFeatures = true;
        sawFeatures = true;
      }
      return inElement ? PART : OUTSIDE;
    }
    if (c == '}' || c == ']')
    {
      if (depth > 0)
        depth--;
      if (depth == 1 && inFeatures)
      {
        inFeatures = false;
        closedFeatures = true;
      }
      if (inElement && depth == 2)
      {
        inElement = false;
        return LAST;
      }
      return inElement ? PART : OUTSIDE;
    }
    if (depth == 1)
    {
      if (c == ',')
        expectKey = true;
      else if (c == ':')
        valueIsFeatures = lastKeyWasFeatures;
    }
    return inElement ? PART : OUTSIDE;
  }

  /** The "features" array was opened and closed again: every element in it
   *  has been reported. False for a truncated or unexpected file. */
  bool complete() const { return sawFeatures && closedFeatures && !inElement; }

private:
  void matchKey(char c)
  {
    // "features" is already in the firmware as a JSON key, so this literal
    // costs no extra static RAM on the ESP8266.
    const char *key = "features";
    if (keyMatches && key[keyPos] == c)
      keyPos++;
    else
      keyMatches = false;
  }

  void endString()
  {
    inString = false;
    if (readingKey)
    {
      const char *key = "features";
      lastKeyWasFeatures = keyMatches && key[keyPos] == '\0';
      readingKey = false;
    }
  }

  unsigned char depth = 0;
  unsigned char keyPos = 0;
  bool inString = false;
  bool escaped = false;
  bool readingKey = false;
  bool keyMatches = false;
  bool expectKey = false;
  bool lastKeyWasFeatures = false;
  bool valueIsFeatures = false;
  bool inFeatures = false;
  bool inElement = false;
  bool sawFeatures = false;
  bool closedFeatures = false;
};

/** Hands every element of the stored "features" array to `each`, as the exact
 *  text it was stored with.
 *
 *  `next()` returns the next byte of the file, or a negative number at its
 *  end. `element` is the buffer the text is gathered in: any string type with
 *  `+= char` and assignment from "" (Arduino String, std::string). `each`
 *  returns false to stop early. The result is true only when the whole array
 *  was read and `each` never asked to stop. */
template <class Next, class Text, class Each>
bool forEachStoredFeature(Next &&next, Text &element, Each &&each)
{
  FeatureScanner scanner;
  element = "";
  for (int c = next(); c >= 0; c = next())
  {
    const FeatureScanner::Step step = scanner.feed(static_cast<char>(c));
    if (step == FeatureScanner::OUTSIDE)
      continue;
    element += static_cast<char>(c);
    if (step == FeatureScanner::LAST)
    {
      if (!each(element))
        return false;
      element = "";
    }
  }
  return scanner.complete();
}

} // namespace storedfeatures
