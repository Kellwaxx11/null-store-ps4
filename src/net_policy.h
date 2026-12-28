#pragma once

#include <cctype>
#include <string>

// Network policy helpers, kept header-only so the host tests can build them.

// The URL as it may appear in a log line. Everything from '?' on is dropped: query
// strings can carry API keys (TorBox download links take the key as token=).
inline std::string urlForLog(const std::string& url)
{
    const size_t query = url.find('?');
    return query == std::string::npos ? url : url.substr(0, query) + "?...";
}

// True when a redirect from a secure request would send it to plain HTTP.
// Scheme names are case-insensitive, so "HTTP://" counts too.
inline bool isSchemeDowngrade(const std::string& fromScheme, const std::string& to)
{
    if (fromScheme != "https") {
        return false;
    }
    std::string scheme = to.substr(0, 7);
    for (char& c : scheme) {
        c = static_cast<char>(tolower(static_cast<unsigned char>(c)));
    }
    return scheme == "http://";
}
