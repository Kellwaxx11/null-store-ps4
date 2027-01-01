#include "../src/recent_fetches.h"
#include "../src/source_retry.h"
#include <cassert>
#include <iostream>

static FetchAnswer answer(int status, int retryAfter = 0, bool final = false)
{
    FetchAnswer result;
    result.status = status;
    result.retryAfter = retryAfter;
    result.final = final;
    return result;
}

static void testDelays()
{
    // A busy site is asked again after 1, 2, 4 and 8 seconds.
    for (int status : {429, 502, 503, 504}) {
        assert(sourceRetryDelay(answer(status), 1, 100) == 1000);
        assert(sourceRetryDelay(answer(status), 2, 1200) == 2000);
        assert(sourceRetryDelay(answer(status), 3, 3300) == 4000);
        assert(sourceRetryDelay(answer(status), 4, 7400) == 8000);
        assert(sourceRetryDelay(answer(status), 5, 15500) == -1);
    }
    // A wait the site asks for counts, unless nobody would sit through it.
    assert(sourceRetryDelay(answer(429, 5), 1, 0) == 5000);
    assert(sourceRetryDelay(answer(429, 1), 3, 0) == 4000);
    assert(sourceRetryDelay(answer(429, 60), 1, 0) == -1);
    assert(sourceRetryDelay(answer(429, 2147483647), 1, 0) == -1);
    assert(sourceRetryDelay(answer(429, -5), 1, 0) == 1000);
    // A dropped connection is tried twice more. An unreachable site takes 8 seconds each time.
    assert(sourceRetryDelay(answer(0), 1, 8000) == 1000);
    assert(sourceRetryDelay(answer(0), 2, 17000) == 1000);
    assert(sourceRetryDelay(answer(0), 3, 18000) == -1);
    assert(sourceRetryDelay(answer(0), 1, 29500) == -1);
    // A real answer is final, and so is a request that cannot work.
    for (int status : {200, 301, 401, 403, 404, 410, 500}) assert(sourceRetryDelay(answer(status), 1, 0) == -1);
    assert(sourceRetryDelay(answer(0, 0, true), 1, 0) == -1);
}

static void testRecent()
{
    RecentFetches recent;
    const auto now = RecentFetches::Clock::now();
    std::string body;
    assert(!recent.take("a", body, now));
    recent.put("a", "page", now);
    recent.put("b", "torrent", now);
    assert(recent.take("a", body, now) && body == "page");
    assert(!recent.take("a", body, now)); // a retry asks the site
    assert(recent.take("b", body, now + std::chrono::minutes(4)) && body == "torrent");
    recent.put("a", "old", now);
    recent.put("a", "new", now);
    assert(recent.take("a", body, now) && body == "new" && !recent.take("a", body, now));
    recent.put("a", "page", now);
    assert(!recent.take("a", body, now + std::chrono::minutes(6)));
    // An empty answer is not an answer, and memory use stays bounded.
    recent.put("a", "", now);
    recent.put("b", std::string(RecentFetches::kMaxBytes + 1, 'x'), now);
    assert(!recent.take("a", body, now) && !recent.take("b", body, now));
    recent.put("a", std::string(RecentFetches::kMaxBytes / 2, 'a'), now);
    recent.put("b", std::string(RecentFetches::kMaxBytes / 2, 'b'), now);
    recent.put("c", "c", now);
    assert(!recent.take("a", body, now) && recent.take("b", body, now) && recent.take("c", body, now));
}

int main()
{
    testDelays();
    testRecent();
    std::cout << "Busy source sites are asked again and recent answers used once.\n";
}
