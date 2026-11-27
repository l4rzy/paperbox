// SPDX-FileCopyrightText: 2026 l4rzy <me@23ro.org>
// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef PAPERBOX_HOST_CANCELLATION_STATE_HPP
#define PAPERBOX_HOST_CANCELLATION_STATE_HPP
#include <condition_variable>
#include <mutex>
#include <paperbox/file_descriptor.hpp>

namespace paperbox::host::detail {

struct CancellationState {
    CancellationState();
    ~CancellationState();
    void request();
    mutable std::mutex mutex;
    std::condition_variable ready;
    bool requested = false;
    ::paperbox::FileDescriptor descriptor;
    void* cookie;
};

} // namespace paperbox::host::detail
#endif
