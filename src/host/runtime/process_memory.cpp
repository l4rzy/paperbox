// SPDX-FileCopyrightText: 2026 l4rzy <me@23ro.org>
// SPDX-License-Identifier: GPL-3.0-or-later

#include "host/runtime/process_memory.hpp"

#include <charconv>
#include <fstream>
#include <limits>
#include <string>

#ifdef __linux__
#include <unistd.h>
#endif

namespace paperbox::host {

std::optional<std::uint64_t> processResidentBytes(std::int64_t pid)
{
#ifdef __linux__
    if (pid <= 0)
        return std::nullopt;
    std::ifstream status("/proc/" + std::to_string(pid) + "/statm");
    // statm is a single short line: size resident shared text lib data dt.
    std::string size, residentText;
    if (!(status >> size >> residentText))
        return std::nullopt;
    std::uint64_t resident = 0;
    const auto end = residentText.data() + residentText.size();
    const auto parsed = std::from_chars(residentText.data(), end, resident);
    if (parsed.ec != std::errc { } || parsed.ptr != end)
        return std::nullopt;
    const long pageSize = ::sysconf(_SC_PAGESIZE);
    if (pageSize <= 0 || resident > std::numeric_limits<std::uint64_t>::max() / static_cast<std::uint64_t>(pageSize))
        return std::nullopt;
    return resident * static_cast<std::uint64_t>(pageSize);
#else
    (void)pid;
    return std::nullopt;
#endif
}

} // namespace paperbox::host
