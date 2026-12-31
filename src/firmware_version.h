#pragma once

#include <cstddef>
#include <string_view>

namespace ns {

// OpenOrbis returns a fixed buffer. Accept the displayed version or its
// full system form (14.020.xxx), never a prefix of an unknown version.
template <std::size_t N>
inline bool isFirmware1402(int result, const char (&buffer)[N])
{
    if (result != 0) return false;
    std::string_view version(buffer, N);
    const auto end = version.find('\0');
    if (end == std::string_view::npos) return false;
    version = version.substr(0, end);
    while (!version.empty() && version.front() == ' ') version.remove_prefix(1);
    while (!version.empty() && version.back() == ' ') version.remove_suffix(1);
    return version == "14.02" ||
           (version.size() == 10 && version.substr(0, 7) == "14.020." &&
            version.find_first_not_of("0123456789", 7) == std::string_view::npos);
}

} // namespace ns
