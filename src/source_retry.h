#pragma once

#include <algorithm>
#include <cstdint>

// The sites of the catalogue are often busy: they answer 429 or drop a
// connection, and serve the same address a few seconds later. One request that
// failed must not look like a broken page.
struct FetchAnswer {
    int status = 0;     // HTTP status; 0 when no answer arrived
    int retryAfter = 0; // seconds the site asks to wait; 0 when it does not say
    bool final = false; // asking again ends the same way: unknown host, answer too large
};

// Milliseconds to wait after `failures` failed requests before asking again, or
// -1 to give up. `elapsed` is the time since the first request started: requests
// and waits together stay within half a minute, because somebody is watching.
inline int sourceRetryDelay(const FetchAnswer& answer, int failures, int64_t elapsed)
{
    constexpr int64_t kLongest = 30000;
    const bool busy = answer.status == 429 || (answer.status >= 502 && answer.status <= 504);
    if (answer.final || (answer.status && !busy) || failures < 1 || failures > (busy ? 4 : 2)) return -1;
    const int64_t asked = static_cast<int64_t>(std::max(0, answer.retryAfter)) * 1000;
    const int64_t delay = std::max(asked, busy ? int64_t{1000} << (failures - 1) : int64_t{1000});
    return elapsed + delay > kLongest ? -1 : static_cast<int>(delay);
}
