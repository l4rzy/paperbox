// SPDX-FileCopyrightText: 2026 l4rzy <me@23ro.org>
// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef PAPERBOX_LOGGING_HPP
#define PAPERBOX_LOGGING_HPP

#include <string_view>

/// Diagnostic logging helpers.
namespace paperbox::log {

/// Severity used for a diagnostic message.
enum class Level {
    Critical,
    Warning,
    Debug,
};

/// Writes a timestamped diagnostic to std::clog and serializes concurrent calls.
/// Callers decide when to emit debug messages and supply the component label.
void write(Level level, std::string_view component, std::string_view message);

} // namespace paperbox::log

#endif // PAPERBOX_LOGGING_HPP
