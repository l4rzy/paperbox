// SPDX-FileCopyrightText: 2026 l4rzy <me@23ro.org>
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "internal/protocol/types.hpp"

#include <utility>

namespace paperbox::worker::runtime {

namespace protocol = ::paperbox::internal::protocol;

template <typename T> protocol::ResponseMessage success(std::uint64_t id, T payload)
{
    return {id, protocol::ResponsePayload{std::move(payload)}, std::nullopt};
}

inline protocol::ResponseMessage success(std::uint64_t id) noexcept { return {id, std::monostate{}, std::nullopt}; }

inline protocol::ResponseMessage failure(std::uint64_t id, model::ErrorCode code, std::string operation,
                                         std::string message)
{
    return {id, std::monostate{}, protocol::Error{code, std::move(operation), std::move(message)}};
}

} // namespace paperbox::worker::runtime
