// SPDX-FileCopyrightText: 2026 l4rzy <me@23ro.org>
// SPDX-License-Identifier: GPL-3.0-or-later

#include "host/runtime/process_memory.hpp"

#include <cstdio>
#include <initializer_list>
#include <limits>
#include <unistd.h>

int main()
{
    for (const auto pid : { std::int64_t { 0 }, std::int64_t { -1 }, std::numeric_limits<std::int64_t>::max() }) {
        if (::paperbox::host::processResidentBytes(pid)) {
            std::fprintf(stderr, "unexpected memory reading for PID %lld\n", static_cast<long long>(pid));
            return 1;
        }
    }
    const auto resident = ::paperbox::host::processResidentBytes(::getpid());
#ifdef __linux__
    if (!resident || *resident == 0) {
        std::fputs("missing resident memory for current process\n", stderr);
        return 1;
    }
#else
    if (resident)
        return 1;
#endif
}
