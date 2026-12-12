#pragma once
#include "Arduino.h"
struct HostLog
{
  template <typename... A> void notice(A...) {}
  template <typename... A> void warning(A...) {}
  template <typename... A> void error(A...) {}
  template <typename... A> void trace(A...) {}
  template <typename... A> void verbose(A...) {}
  template <typename... A> void fatal(A...) {}
  template <typename... A> void begin(A...) {}
};
extern HostLog Log;
