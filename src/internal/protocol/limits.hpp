// SPDX-FileCopyrightText: 2026 l4rzy <me@23ro.org>
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef PAPERBOX_INTERNAL_PROTOCOL_LIMITS_HPP
#define PAPERBOX_INTERNAL_PROTOCOL_LIMITS_HPP
#include "internal/model/limits.hpp"

namespace paperbox::internal::protocol::limit {

inline constexpr std::size_t MaxEpubAcceleratorBytes = 512U * 1024U;

// --- Control-Channel Serialized Message Limits ---
inline constexpr std::uint32_t MaxControlMessageBytes = 64U * 1024U * 1024U;

// Upper bound on concurrently live render-frame slots. The worker never creates
// more than this per session; the host refuses to cache beyond it, so a
// hostile worker cannot grow host memory. Keep both sides on this one value.
inline constexpr std::size_t MaxFrameSlotCount = 8;

// --- Serialization & Protocol Decoding Limits ---
inline constexpr std::size_t MaxDepth = 32;
// zpp applies this limit to each decoded container allocation, not to the
// aggregate allocation of a complete message.
inline constexpr std::size_t MaxContainerAllocationBytes = 32U * 1024U * 1024U;

static_assert(::paperbox::limit::MaxExportPages * sizeof(std::int32_t) == MaxContainerAllocationBytes);

} // namespace paperbox::internal::protocol::limit
#endif // PAPERBOX_INTERNAL_PROTOCOL_LIMITS_HPP
