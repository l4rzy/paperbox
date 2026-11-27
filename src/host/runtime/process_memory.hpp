// SPDX-FileCopyrightText: 2026 l4rzy <me@23ro.org>
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef PAPERBOX_HOST_PROCESS_MEMORY_HPP
#define PAPERBOX_HOST_PROCESS_MEMORY_HPP

#include <cstdint>
#include <optional>

namespace paperbox::host {

/// Resident memory of a process in bytes, or nullopt when the process does not
/// exist or its status is unreadable. Implemented via /proc; only Linux is
/// supported and every other platform always returns nullopt.
std::optional<std::uint64_t> processResidentBytes(std::int64_t pid);

} // namespace paperbox::host

#endif // PAPERBOX_HOST_PROCESS_MEMORY_HPP
