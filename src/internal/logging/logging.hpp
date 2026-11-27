// SPDX-FileCopyrightText: 2026 l4rzy <me@23ro.org>
// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef PAPERBOX_INTERNAL_LOGGING_HPP
#define PAPERBOX_INTERNAL_LOGGING_HPP

#include <paperbox/logging.hpp>

#define PAPERBOX_LOG(level, component, message) PAPERBOX_LOG_##level((component), (message))
#define PAPERBOX_LOG_critical(component, message)                                                                      \
    ::paperbox::log::write(::paperbox::log::Level::Critical, (component), (message))
#define PAPERBOX_LOG_warning(component, message)                                                                       \
    ::paperbox::log::write(::paperbox::log::Level::Warning, (component), (message))

#ifdef PAPERBOX_DEBUG_ENABLED
#define PAPERBOX_LOG_debug(component, message)                                                                         \
    ::paperbox::log::write(::paperbox::log::Level::Debug, (component), (message))
#else
#define PAPERBOX_LOG_debug(...)                                                                                        \
    do {                                                                                                               \
    } while (false)
#endif

#endif // PAPERBOX_INTERNAL_LOGGING_HPP
