// Host stand-in for the Arduino core (ESP8266 flavour), just enough to build
// the firmware's payload code with the host compiler: tools/payload_golden/.
// PROGMEM is real memory here; F()/PSTR()/FPSTR() keep their types, so
// ArduinoJson and String take the same flash-string code paths as on the board.
#pragma once
#include <stdint.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <stdarg.h>
#include <math.h>
#include <ctype.h>
#include <string>
#include <algorithm>

#ifndef ARDUINO
#define ARDUINO 10819
#endif

#define PROGMEM
#define ICACHE_RAM_ATTR
#define IRAM_ATTR
#define ICACHE_FLASH_ATTR
class __FlashStringHelper;
#define PSTR(s) (s)
#define F(s) (reinterpret_cast<const __FlashStringHelper *>(PSTR(s)))
#define FPSTR(p) (reinterpret_cast<const __FlashStringHelper *>(p))
#define PGM_P const char *
#define PGM_VOID_P const void *
#define pgm_read_byte(p) (*reinterpret_cast<const uint8_t *>(p))
#define pgm_read_word(p) (*reinterpret_cast<const uint16_t *>(p))
#define pgm_read_dword(p) (*reinterpret_cast<const uint32_t *>(p))
#define pgm_read_float(p) (*reinterpret_cast<const float *>(p))
#define pgm_read_ptr(p) (*(void *const *)(p))
#define strlen_P strlen
#define strnlen_P strnlen
#define strcmp_P strcmp
#define strncmp_P strncmp
#define strcasecmp_P strcasecmp
#define strcpy_P strcpy
#define strncpy_P strncpy
#define strcat_P strcat
#define strstr_P strstr
#define memcpy_P memcpy
#define memcmp_P memcmp
#define sprintf_P sprintf
#define snprintf_P snprintf
#define vsnprintf_P vsnprintf
#define printf_P printf

#define HIGH 1
#define LOW 0
#define INPUT 0
#define OUTPUT 1
#define INPUT_PULLUP 2
#define OUTPUT_OPEN_DRAIN 3
#define CHANGE 3
#define RISING 1
#define FALLING 2
#define CR "\n"
#ifndef constrain
#define constrain(v, lo, hi) ((v) < (lo) ? (lo) : ((v) > (hi) ? (hi) : (v)))
#endif
#ifndef PI
#define PI 3.14159265358979323846
#endif
#define DEC 10
#define HEX 16
#define BIN 2
typedef uint8_t byte;
using std::min;
using std::max;
using std::isnan;
using std::isinf;
typedef bool boolean;

#if defined(__GLIBC__) && (__GLIBC__ < 2 || (__GLIBC__ == 2 && __GLIBC_MINOR__ < 38))
// glibc before 2.38 has no strlcpy; the firmware uses it everywhere.
inline size_t strlcpy(char *dst, const char *src, size_t size)
{
  const size_t length = strlen(src);
  if (size)
  {
    const size_t n = length < size - 1 ? length : size - 1;
    memcpy(dst, src, n);
    dst[n] = 0;
  }
  return length;
}
#endif

unsigned long millis();
unsigned long micros();
void delay(unsigned long);
void delayMicroseconds(unsigned int);
void yield();
inline void noInterrupts() {}
inline void interrupts() {}
void pinMode(uint8_t, uint8_t);
void digitalWrite(uint8_t, uint8_t);
int digitalRead(uint8_t);
int analogRead(uint8_t);
void analogWrite(uint8_t, int);
long random(long);
long random(long, long);

class String
{
public:
  String() {}
  String(const char *text) : s(text ? text : "") {}
  String(const char *text, size_t n) : s(text ? std::string(text, n) : std::string()) {}
  String(const __FlashStringHelper *text) : s(text ? reinterpret_cast<const char *>(text) : "") {}
  String(const std::string &text) : s(text) {}
  explicit String(char c) : s(1, c) {}
  explicit String(unsigned char v, unsigned char base = 10) { fromUnsigned(v, base); }
  explicit String(int v, unsigned char base = 10) { fromSigned(v, base); }
  explicit String(unsigned int v, unsigned char base = 10) { fromUnsigned(v, base); }
  explicit String(long v, unsigned char base = 10) { fromSigned(v, base); }
  explicit String(unsigned long v, unsigned char base = 10) { fromUnsigned(v, base); }
  explicit String(long long v, unsigned char base = 10) { fromSigned(v, base); }
  explicit String(unsigned long long v, unsigned char base = 10) { fromUnsigned(v, base); }
  explicit String(float v, unsigned char decimals = 2) { fromDouble(v, decimals); }
  explicit String(double v, unsigned char decimals = 2) { fromDouble(v, decimals); }

  const char *c_str() const { return s.c_str(); }
  unsigned int length() const { return (unsigned int)s.size(); }
  bool isEmpty() const { return s.empty(); }
  void clear() { s.clear(); }
  bool reserve(unsigned int n) { s.reserve(n); return true; }
  char *begin() { return &s[0]; }
  char *end() { return &s[0] + s.size(); }
  const char *begin() const { return s.c_str(); }
  const char *end() const { return s.c_str() + s.size(); }

  String &operator=(const char *text) { s = text ? text : ""; return *this; }
  String &operator=(const __FlashStringHelper *text) { s = text ? reinterpret_cast<const char *>(text) : ""; return *this; }

  bool concat(const String &o) { s += o.s; return true; }
  bool concat(const char *o) { if (o) s += o; return true; }
  bool concat(const char *o, unsigned int n) { if (o) s.append(o, n); return true; }
  bool concat(const __FlashStringHelper *o) { return concat(reinterpret_cast<const char *>(o)); }
  bool concat(char c) { s += c; return true; }
  bool concat(unsigned char v) { return concat(String(v)); }
  bool concat(int v) { return concat(String(v)); }
  bool concat(unsigned int v) { return concat(String(v)); }
  bool concat(long v) { return concat(String(v)); }
  bool concat(unsigned long v) { return concat(String(v)); }
  bool concat(long long v) { return concat(String(v)); }
  bool concat(unsigned long long v) { return concat(String(v)); }
  bool concat(float v) { return concat(String(v)); }
  bool concat(double v) { return concat(String(v)); }
  template <typename T>
  String &operator+=(const T &v) { concat(v); return *this; }

  int compareTo(const String &o) const { return s.compare(o.s); }
  bool equals(const String &o) const { return s == o.s; }
  bool equals(const char *o) const { return s == (o ? o : ""); }
  bool equalsIgnoreCase(const String &o) const
  {
    if (s.size() != o.s.size()) return false;
    for (size_t i = 0; i < s.size(); ++i)
      if (tolower((unsigned char)s[i]) != tolower((unsigned char)o.s[i])) return false;
    return true;
  }
  bool operator==(const String &o) const { return s == o.s; }
  bool operator==(const char *o) const { return s == (o ? o : ""); }
  bool operator!=(const String &o) const { return s != o.s; }
  bool operator!=(const char *o) const { return !(*this == o); }
  bool operator<(const String &o) const { return s < o.s; }
  bool startsWith(const String &p) const { return s.compare(0, p.s.size(), p.s) == 0; }
  bool startsWith(const String &p, unsigned int from) const { return from <= s.size() && s.compare(from, p.s.size(), p.s) == 0; }
  bool endsWith(const String &p) const { return s.size() >= p.s.size() && s.compare(s.size() - p.s.size(), p.s.size(), p.s) == 0; }
  char charAt(unsigned int i) const { return i < s.size() ? s[i] : 0; }
  void setCharAt(unsigned int i, char c) { if (i < s.size()) s[i] = c; }
  char operator[](unsigned int i) const { return charAt(i); }
  char &operator[](unsigned int i) { return s[i]; }
  int indexOf(char c, unsigned int from = 0) const { size_t p = s.find(c, from); return p == std::string::npos ? -1 : (int)p; }
  int indexOf(const String &t, unsigned int from = 0) const { size_t p = s.find(t.s, from); return p == std::string::npos ? -1 : (int)p; }
  int lastIndexOf(char c) const { size_t p = s.rfind(c); return p == std::string::npos ? -1 : (int)p; }
  int lastIndexOf(const String &t) const { size_t p = s.rfind(t.s); return p == std::string::npos ? -1 : (int)p; }
  String substring(unsigned int from) const { return from >= s.size() ? String() : String(s.substr(from)); }
  String substring(unsigned int from, unsigned int to) const
  {
    if (from > to) std::swap(from, to);
    if (from >= s.size()) return String();
    return String(s.substr(from, std::min<size_t>(to, s.size()) - from));
  }
  void replace(const String &a, const String &b)
  {
    if (a.s.empty()) return;
    size_t p = 0;
    while ((p = s.find(a.s, p)) != std::string::npos) { s.replace(p, a.s.size(), b.s); p += b.s.size(); }
  }
  void replace(char a, char b) { std::replace(s.begin(), s.end(), a, b); }
  void remove(unsigned int index) { if (index < s.size()) s.erase(index); }
  void remove(unsigned int index, unsigned int count) { if (index < s.size()) s.erase(index, count); }
  void toLowerCase() { for (auto &c : s) c = (char)tolower((unsigned char)c); }
  void toUpperCase() { for (auto &c : s) c = (char)toupper((unsigned char)c); }
  void trim()
  {
    size_t a = 0, b = s.size();
    while (a < b && isspace((unsigned char)s[a])) a++;
    while (b > a && isspace((unsigned char)s[b - 1])) b--;
    s = s.substr(a, b - a);
  }
  long toInt() const { return atol(s.c_str()); }
  float toFloat() const { return (float)atof(s.c_str()); }
  double toDouble() const { return atof(s.c_str()); }
  void toCharArray(char *buf, unsigned int size, unsigned int index = 0) const
  {
    if (!size || !buf) return;
    strncpy(buf, index < s.size() ? s.c_str() + index : "", size - 1);
    buf[size - 1] = 0;
  }
  void getBytes(unsigned char *buf, unsigned int size, unsigned int index = 0) const { toCharArray((char *)buf, size, index); }

  // ArduinoJson writes into a String through these.
  size_t write(uint8_t c) { s += (char)c; return 1; }
  size_t write(const uint8_t *p, size_t n) { s.append((const char *)p, n); return n; }

private:
  std::string s;
  template <typename T>
  void fromUnsigned(T v, unsigned char base)
  {
    char buf[70];
    int i = 69;
    buf[i] = 0;
    if (v == 0) buf[--i] = '0';
    while (v) { int d = (int)(v % base); buf[--i] = (char)(d < 10 ? '0' + d : 'a' + d - 10); v /= base; }
    s = buf + i;
  }
  template <typename T>
  void fromSigned(T v, unsigned char base)
  {
    if (v < 0 && base == 10) { fromUnsigned((unsigned long long)(-(long long)v), base); s = "-" + s; }
    else fromUnsigned((unsigned long long)v, base);
  }
  void fromDouble(double v, unsigned char decimals)
  {
    char buf[64];
    snprintf(buf, sizeof(buf), "%.*f", decimals, v);
    s = buf;
  }
};

inline String operator+(const String &a, const String &b) { String r(a); r.concat(b); return r; }
inline String operator+(const String &a, const char *b) { String r(a); r.concat(b); return r; }
inline String operator+(const char *a, const String &b) { String r(a); r.concat(b); return r; }
inline String operator+(const String &a, const __FlashStringHelper *b) { String r(a); r.concat(b); return r; }
inline String operator+(const String &a, char b) { String r(a); r.concat(b); return r; }
inline String operator+(const String &a, int b) { String r(a); r.concat(b); return r; }
inline String operator+(const String &a, unsigned int b) { String r(a); r.concat(b); return r; }
inline String operator+(const String &a, long b) { String r(a); r.concat(b); return r; }
inline String operator+(const String &a, unsigned long b) { String r(a); r.concat(b); return r; }
inline String operator+(const String &a, float b) { String r(a); r.concat(b); return r; }
inline String operator+(const String &a, double b) { String r(a); r.concat(b); return r; }
inline bool operator==(const char *a, const String &b) { return b == a; }

class Print;
class Printable
{
public:
  virtual ~Printable() {}
  virtual size_t printTo(Print &p) const = 0;
};

class Print
{
public:
  virtual ~Print() {}
  virtual size_t write(uint8_t) = 0;
  virtual size_t write(const uint8_t *buffer, size_t size)
  {
    size_t n = 0;
    while (size--) n += write(*buffer++);
    return n;
  }
  size_t print(const char *t) { return write((const uint8_t *)t, strlen(t)); }
  size_t print(const String &t) { return print(t.c_str()); }
  size_t println(const char *t = "") { return print(t) + print("\n"); }
  size_t printf(const char *, ...) { return 0; }
};

class Stream : public Print
{
public:
  virtual int available() { return 0; }
  virtual int read() { return -1; }
  virtual int peek() { return -1; }
  size_t readBytes(char *, size_t) { return 0; }
  size_t readBytes(uint8_t *, size_t) { return 0; }
  void setTimeout(unsigned long) {}
};

class HardwareSerial : public Stream
{
public:
  void begin(unsigned long) {}
  void begin(unsigned long, int) {}
  void end() {}
  size_t write(uint8_t) override { return 1; }
  using Print::write;
  void flush() {}
  operator bool() const { return true; }
};
extern HardwareSerial Serial;
extern HardwareSerial Serial1;

class IPAddress
{
public:
  IPAddress() {}
  IPAddress(uint8_t a, uint8_t b, uint8_t c, uint8_t d) : octets{a, b, c, d} {}
  IPAddress(uint32_t) {}
  bool fromString(const char *text)
  {
    unsigned a, b, c, d;
    if (sscanf(text, "%u.%u.%u.%u", &a, &b, &c, &d) != 4) return false;
    octets[0] = (uint8_t)a; octets[1] = (uint8_t)b; octets[2] = (uint8_t)c; octets[3] = (uint8_t)d;
    return true;
  }
  bool fromString(const String &text) { return fromString(text.c_str()); }
  String toString() const
  {
    char buf[16];
    snprintf(buf, sizeof(buf), "%u.%u.%u.%u", octets[0], octets[1], octets[2], octets[3]);
    return String(buf);
  }
  bool isSet() const { return octets[0] || octets[1] || octets[2] || octets[3]; }
  operator uint32_t() const { return (uint32_t)octets[0] | ((uint32_t)octets[1] << 8) | ((uint32_t)octets[2] << 16) | ((uint32_t)octets[3] << 24); }
  uint8_t operator[](int i) const { return octets[i]; }
  bool operator==(const IPAddress &o) const { return memcmp(octets, o.octets, 4) == 0; }

private:
  uint8_t octets[4] = {0, 0, 0, 0};
};

struct HostEsp
{
  uint32_t getFreeHeap() { return 30000; }
  uint8_t getHeapFragmentation() { return 12; }
  uint32_t getMaxFreeBlockSize() { return 20000; }
  uint32_t getSketchSize() { return 788608; }
  uint32_t getFreeSketchSpace() { return 1310720; }
  uint32_t getChipId() { return 0x123456; }
  uint32_t getFlashChipId() { return 0x1640ef; }
  uint32_t getFlashChipRealSize() { return 4194304; }
  uint32_t getFlashChipSize() { return 4194304; }
  String getResetReason() { return String("Power On"); }
  String getResetInfo() { return String("Fatal exception:0"); }
  String getCoreVersion() { return String("3.1.2"); }
  String getSdkVersion() { return String("2.2.2"); }
  uint8_t getBootVersion() { return 6; }
  uint32_t getCycleCount() { return 0; }
  void restart() {}
  void reset() {}
  void wdtFeed() {}
  bool rtcUserMemoryRead(uint32_t, uint32_t *, size_t) { return false; }
  bool rtcUserMemoryWrite(uint32_t, uint32_t *, size_t) { return false; }
};
extern HostEsp ESP;

#include "WString.h"
