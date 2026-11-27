// SPDX-FileCopyrightText: 2026 l4rzy <me@23ro.org>
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef PAPERBOX_SHARED_TRANSPORT_COMMON_HPP
#define PAPERBOX_SHARED_TRANSPORT_COMMON_HPP

// Shared transport constants and deadline budgets for the host and worker.

namespace paperbox::internal::ipc {

inline constexpr int PROTOCOL_VERSION = 22;

// A separate memfd per render holds MuPDF's cookie. The host writes only the
// first signed 32-bit word (abort); the worker owns the remaining
// progress fields. The worker checks the native cookie layout at compile time.
inline constexpr unsigned RenderCookieBytes = 64;

namespace timeout {

inline constexpr int ControlReadMs = 30'000;
inline constexpr int ControlWriteMs = 30'000;
inline constexpr int GenericOpMs = 5'000;
inline constexpr int HandshakeMs = 30'000;
inline constexpr int RenderMs = 15'000;
inline constexpr int OcrMs = 45'000;
inline constexpr int SignMs = 45'000;
inline constexpr int SignRoundTripMs = 30'000;
inline constexpr int FdChannelTimeoutMs = 5'000;
/// Bound for waiting on an asynchronous export completion notification.
/// Only the awaiting side gives up; the worker job itself is not cancellable.
inline constexpr int ExportMs = 60'000;

} // namespace timeout

} // namespace paperbox::internal::ipc

#endif // PAPERBOX_SHARED_TRANSPORT_COMMON_HPP
