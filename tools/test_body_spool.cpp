// Host test for include/BodySpool.h: the bookkeeping behind POST /config and
// POST /restore keeping their body on flash instead of in RAM.
//
// tools/test_body_spool.py builds and runs this with the host compiler. The
// "requests" are just distinct addresses: the spool compares them, never reads
// through them.

#include "BodySpool.h"

#include <cstdio>
#include <cstring>
#include <string>

static int failures = 0;
#define CHECK(cond)                                                                 \
  do                                                                                \
  {                                                                                 \
    if (!(cond))                                                                    \
    {                                                                               \
      std::fprintf(stderr, "%s:%d: CHECK(%s) failed\n", __FILE__, __LINE__, #cond); \
      failures++;                                                                   \
    }                                                                               \
  } while (0)

using bodyspool::Spool;
using bodyspool::Verdict;

namespace
{
const size_t kLimit = 16384;

// What the handler does with each chunk: next(), then the "file" takes the
// bytes (or fewer, when `shortBy` says the write fell short).
void feed(Spool &spool, const void *request, const std::string &body, size_t chunk,
          std::string &file, size_t shortBy = 0)
{
  for (size_t index = 0; index < body.size(); index += chunk)
  {
    const size_t length = body.size() - index < chunk ? body.size() - index : chunk;
    if (!spool.next(request, index, length))
      continue;
    const size_t taken = length > shortBy ? length - shortBy : 0;
    file.append(body, index, taken);
    spool.stored(taken == length, length);
  }
}

std::string configBody(size_t size)
{
  std::string body = "{\"features\":[";
  while (body.size() + 3 < size)
    body += "0,";
  body += "0]}";
  return body;
}
} // namespace

static void anAuthorizedBodyIsKeptWholeAndParsed()
{
  Spool spool;
  int request = 0;
  const std::string body = configBody(2422); // the bench board's full save
  CHECK(spool.claim(&request, true, body.size(), kLimit, 1000));
  std::string file;
  feed(spool, &request, body, 1436, file); // the size lwIP hands it over in
  CHECK(file == body);
  CHECK(spool.finish(&request, true, body.size(), kLimit) == Verdict::PARSE);
  CHECK(spool.owns(&request));
  spool.release(&request);
  CHECK(!spool.owns(&request));
}

static void anUnauthorizedAttemptKeepsNothing()
{
  // Digest authentication: the first attempt carries the whole body and no
  // valid credentials. Nothing may be kept for it, and it must not hold the
  // file against the authenticated retry that follows at once.
  Spool spool;
  int first = 0, retry = 0;
  const std::string body = configBody(2502); // the bench board's restore
  CHECK(!spool.claim(&first, false, body.size(), kLimit, 1000));
  std::string file;
  feed(spool, &first, body, 1436, file);
  CHECK(file.empty());
  CHECK(spool.finish(&first, false, body.size(), kLimit) == Verdict::CHALLENGE);
  CHECK(!spool.owns(&first));

  CHECK(spool.claim(&retry, true, body.size(), kLimit, 1001));
  feed(spool, &retry, body, 1436, file);
  CHECK(file == body);
  CHECK(spool.finish(&retry, true, body.size(), kLimit) == Verdict::PARSE);
  // The first attempt finishing late changes nothing for the retry.
  spool.release(&first);
  CHECK(spool.owns(&retry));
}

static void sizesTheLibraryRefusedAreStillRefused()
{
  Spool spool;
  int request = 0;
  CHECK(!spool.claim(&request, true, kLimit + 1, kLimit, 1000));
  CHECK(spool.finish(&request, true, kLimit + 1, kLimit) == Verdict::TOO_LARGE);
  CHECK(!spool.claim(&request, true, 0, kLimit, 1000));
  CHECK(spool.finish(&request, true, 0, kLimit) == Verdict::EMPTY);
  // Authorization is answered before the size: a stranger learns nothing.
  CHECK(spool.finish(&request, false, kLimit + 1, kLimit) == Verdict::CHALLENGE);
}

static void oneBodyAtATimeAndAnAbandonedOneLetsGo()
{
  Spool spool;
  int owner = 0, other = 0, later = 0;
  CHECK(spool.claim(&owner, true, 100, kLimit, 5000));
  // A second body while the first is arriving is refused as busy, and its
  // chunks are never written over the owner's.
  CHECK(!spool.claim(&other, true, 100, kLimit, 5000 + Spool::kStaleMs - 1));
  CHECK(!spool.next(&other, 0, 50));
  CHECK(spool.finish(&other, true, 100, kLimit) == Verdict::BUSY);
  // Its release does not free the owner's file.
  spool.release(&other);
  CHECK(spool.owns(&owner));
  // The owner's client went away mid-body: after kStaleMs the next one takes it.
  CHECK(spool.claim(&later, true, 100, kLimit, 5000 + Spool::kStaleMs));
  CHECK(spool.owns(&later));
  CHECK(!spool.owns(&owner));
  CHECK(!spool.next(&owner, 50, 50));
}

static void theStaleClockSurvivesMillisWrapping()
{
  Spool spool;
  int owner = 0, later = 0;
  const uint32_t nearWrap = 0xFFFFFFFFu - 100u;
  CHECK(spool.claim(&owner, true, 10, kLimit, nearWrap));
  CHECK(!spool.claim(&later, true, 10, kLimit, nearWrap + 50u)); // wrapped, 50 ms on
  CHECK(spool.claim(&later, true, 10, kLimit, nearWrap + Spool::kStaleMs));
}

static void aGapAnOverrunOrAShortWriteBreaksTheBody()
{
  {
    Spool spool;
    int request = 0;
    CHECK(spool.claim(&request, true, 100, kLimit, 0));
    CHECK(spool.next(&request, 0, 40));
    spool.stored(true, 40);
    CHECK(!spool.next(&request, 60, 40)); // 40..60 never arrived
    CHECK(spool.finish(&request, true, 100, kLimit) == Verdict::BROKEN);
  }
  {
    Spool spool;
    int request = 0;
    CHECK(spool.claim(&request, true, 100, kLimit, 0));
    CHECK(spool.next(&request, 0, 80));
    spool.stored(true, 80);
    CHECK(!spool.next(&request, 80, 40)); // past the announced length
    CHECK(spool.finish(&request, true, 100, kLimit) == Verdict::BROKEN);
  }
  {
    Spool spool;
    int request = 0;
    std::string file;
    const std::string body = configBody(2422);
    CHECK(spool.claim(&request, true, body.size(), kLimit, 0));
    feed(spool, &request, body, 1436, file, 1); // flash full: one byte short
    CHECK(spool.finish(&request, true, body.size(), kLimit) == Verdict::BROKEN);
  }
  {
    // The file could not even be opened.
    Spool spool;
    int request = 0;
    CHECK(spool.claim(&request, true, 100, kLimit, 0));
    spool.stored(false, 0);
    CHECK(!spool.next(&request, 0, 100));
    CHECK(spool.finish(&request, true, 100, kLimit) == Verdict::BROKEN);
  }
  {
    // Fewer bytes than announced (the request ended early).
    Spool spool;
    int request = 0;
    CHECK(spool.claim(&request, true, 100, kLimit, 0));
    CHECK(spool.next(&request, 0, 60));
    spool.stored(true, 60);
    CHECK(spool.finish(&request, true, 100, kLimit) == Verdict::INCOMPLETE);
  }
}

static void aNewBodyStartsClean()
{
  // The same request object (an address reused by the next request) claiming
  // again starts from nothing, not from a broken or half-counted body.
  Spool spool;
  int request = 0;
  CHECK(spool.claim(&request, true, 100, kLimit, 0));
  spool.stored(false, 0);
  CHECK(spool.claim(&request, true, 50, kLimit, 1));
  std::string file;
  feed(spool, &request, std::string(50, 'x'), 1436, file);
  CHECK(spool.finish(&request, true, 50, kLimit) == Verdict::PARSE);
}

static void everyRefusalHasItsStatus()
{
  CHECK(bodyspool::statusOf(Verdict::CHALLENGE) == 401);
  CHECK(bodyspool::statusOf(Verdict::TOO_LARGE) == 413);
  CHECK(bodyspool::statusOf(Verdict::BUSY) == 409);
  CHECK(bodyspool::statusOf(Verdict::EMPTY) == 400);
  CHECK(bodyspool::statusOf(Verdict::INCOMPLETE) == 400);
  CHECK(bodyspool::statusOf(Verdict::BROKEN) == 507);
  CHECK(bodyspool::statusOf(Verdict::PARSE) == 0);
}

int main()
{
  anAuthorizedBodyIsKeptWholeAndParsed();
  anUnauthorizedAttemptKeepsNothing();
  sizesTheLibraryRefusedAreStillRefused();
  oneBodyAtATimeAndAnAbandonedOneLetsGo();
  theStaleClockSurvivesMillisWrapping();
  aGapAnOverrunOrAShortWriteBreaksTheBody();
  aNewBodyStartsClean();
  everyRefusalHasItsStatus();
  if (failures != 0)
  {
    std::fprintf(stderr, "%d check(s) failed\n", failures);
    return 1;
  }
  std::printf("body spool: all checks passed\n");
  return 0;
}
