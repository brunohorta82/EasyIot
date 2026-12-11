#pragma once
// A JSON request body kept on flash while it arrives, instead of in RAM.
//
// The library handler for JSON requests (AsyncCallbackJsonWebHandler) mallocs
// the whole body, parses it into a document while the body is still held, and
// only then hands it over -- before the handler has even checked the password.
// A client that sends the body with its first, unauthenticated attempt (as
// digest authentication has it do) had the device hold and parse the whole
// configuration for an answer of 401, and that copy was still alive when the
// authenticated retry arrived: the retry's parse ran out of memory and the
// library answered a bare 400. An ESP8266 with ten virtual switches could not
// save from the panel or restore a backup (9.250).
//
// The handler built on this keeps nothing for a request that is not
// authorized, writes the body of one that is to a file chunk by chunk, and
// parses it from that file, so the body and its document are never in RAM
// together. This is the bookkeeping of that: who owns the file, whether the
// bytes arrived in order and were all written, and what to answer. One request
// at a time owns the file; a request abandoned half way (the client went away,
// so the handler never finishes it) stops holding it after kStaleMs.
//
// Plain C++ with no Arduino, so the host tests build it as is.

#include <stddef.h>
#include <stdint.h>

namespace bodyspool
{

/** What to do with a request once its body has arrived. */
enum class Verdict : unsigned char
{
  PARSE,      // the whole body is in the file: parse it
  CHALLENGE,  // not authorized: answer the digest challenge, nothing was kept
  TOO_LARGE,  // over the limit: 413, nothing was kept
  BUSY,       // another request held the file while this body arrived: 409
  EMPTY,      // no body: 400, as the library answered
  INCOMPLETE, // fewer or more bytes than announced: 400
  BROKEN      // the file could not be opened or written: 507
};

/** The HTTP status for a verdict other than PARSE (and CHALLENGE, which is the
 *  digest challenge itself). */
inline int statusOf(Verdict verdict)
{
  // Tests, not a switch: on the ESP8266 a switch can become a jump table in
  // .rodata, which is static RAM, and there is none to spare.
  if (verdict == Verdict::CHALLENGE)
    return 401;
  if (verdict == Verdict::TOO_LARGE)
    return 413;
  if (verdict == Verdict::BUSY)
    return 409;
  if (verdict == Verdict::BROKEN)
    return 507;
  if (verdict == Verdict::EMPTY || verdict == Verdict::INCOMPLETE)
    return 400;
  return 0;
}

class Spool
{
public:
  /** A request that owns the file and then never finishes (its client went
   *  away mid-body) holds it no longer than this. */
  static constexpr uint32_t kStaleMs = 10000;

  /** The first chunk of a body. True when `request` now owns the file and the
   *  caller must open it for writing (and call stored(false, 0) if it cannot).
   *  Nothing is kept for a request that is not authorized, announces no body
   *  or more than `limit` bytes, or finds the file held by another request
   *  that is still within kStaleMs. */
  bool claim(const void *request, bool authorized, size_t total, size_t limit,
             uint32_t nowMs)
  {
    if (!authorized || total == 0 || total > limit)
      return false;
    if (owner != nullptr && owner != request &&
        static_cast<uint32_t>(nowMs - sinceMs) < kStaleMs)
      return false;
    owner = request;
    sinceMs = nowMs;
    expected = total;
    received = 0;
    broken = false;
    return true;
  }

  /** Every chunk, the first included: true when these are the next bytes of
   *  the owner's body and the caller must write them, then call stored().
   *  A chunk of the owner's that does not follow on, or runs past the
   *  announced length, breaks the body. */
  bool next(const void *request, size_t index, size_t length)
  {
    if (owner != request || owner == nullptr || broken)
      return false;
    if (index != received || length > expected - received)
    {
      broken = true;
      return false;
    }
    return true;
  }

  /** After writing what next() allowed: `ok` false when the file took fewer
   *  bytes than given, or could not be opened. */
  void stored(bool ok, size_t length)
  {
    if (ok)
      received += length;
    else
      broken = true;
  }

  /** What to answer once the request has arrived. Authorization comes first,
   *  then the size, so a refused request learns nothing about the file. */
  Verdict finish(const void *request, bool authorized, size_t contentLength,
                 size_t limit) const
  {
    if (!authorized)
      return Verdict::CHALLENGE;
    if (contentLength > limit)
      return Verdict::TOO_LARGE;
    if (contentLength == 0)
      return Verdict::EMPTY;
    if (owner != request || owner == nullptr)
      return Verdict::BUSY;
    if (broken)
      return Verdict::BROKEN;
    if (received != expected || expected != contentLength)
      return Verdict::INCOMPLETE;
    return Verdict::PARSE;
  }

  bool owns(const void *request) const { return owner != nullptr && owner == request; }

  /** The owner is done with the file (parsed or refused); the next body may
   *  take it at once. Another request's release changes nothing. */
  void release(const void *request)
  {
    if (owns(request))
    {
      owner = nullptr;
      expected = 0;
      received = 0;
      broken = false;
    }
  }

private:
  const void *owner = nullptr; // compared only, never dereferenced
  uint32_t sinceMs = 0;
  size_t expected = 0;
  size_t received = 0;
  bool broken = false;
};

} // namespace bodyspool
