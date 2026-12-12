#pragma once
#include "Arduino.h"
namespace fs
{
class File : public Stream
{
public:
  File() {}
  explicit operator bool() const { return false; }
  size_t write(uint8_t) override { return 0; }
  using Print::write;
  int available() override { return 0; }
  int read() override { return -1; }
  size_t read(uint8_t *, size_t) { return 0; }
  size_t size() const { return 0; }
  size_t position() const { return 0; }
  bool seek(uint32_t) { return false; }
  void close() {}
  void flush() {}
  const char *name() const { return ""; }
  bool isDirectory() const { return false; }
  File openNextFile() { return File(); }
};
class Dir
{
public:
  bool next() { return false; }
  String fileName() { return String(); }
  size_t fileSize() { return 0; }
  File openFile(const char *) { return File(); }
};
struct FSInfo
{
  size_t totalBytes = 0, usedBytes = 0, blockSize = 0, pageSize = 0, maxOpenFiles = 0, maxPathLength = 0;
};
class FS
{
public:
  bool begin() { return true; }
  void end() {}
  bool format() { return false; }
  bool info(FSInfo &) { return false; }
  File open(const char *, const char *) { return File(); }
  File open(const String &p, const char *m) { return open(p.c_str(), m); }
  bool exists(const char *) { return false; }
  bool exists(const String &) { return false; }
  bool remove(const char *) { return false; }
  bool remove(const String &) { return false; }
  bool rename(const char *, const char *) { return false; }
  bool rename(const String &, const String &) { return false; }
  bool mkdir(const char *) { return false; }
  Dir openDir(const char *) { return Dir(); }
};
} // namespace fs
using fs::File;
using fs::FS;
using fs::Dir;
using fs::FSInfo;
