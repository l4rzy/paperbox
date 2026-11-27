// SPDX-FileCopyrightText: 2026 l4rzy <me@23ro.org>
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef PAPERBOX_SHARED_PROTOCOL_IPC_DEBUG_HPP
#define PAPERBOX_SHARED_PROTOCOL_IPC_DEBUG_HPP

#ifdef PAPERBOX_DEBUG_ENABLED

#include "internal/protocol/types.hpp"
#include <sstream>
#include <string>

#include <paperbox/model/types.hpp>

namespace paperbox::internal::ipc::debug {

namespace detail {

void page(std::ostringstream& out, const ::paperbox::model::PageInfo& value);

}

std::string request(const ::paperbox::internal::protocol::RequestMessage& message, bool colorize = false);
std::string response(const ::paperbox::internal::protocol::ResponseMessage& message, bool colorize = false);
std::string notification(const ::paperbox::internal::protocol::NotificationMessage& message, bool colorize = false);

} // namespace paperbox::internal::ipc::debug

#endif // PAPERBOX_DEBUG_ENABLED

#endif // PAPERBOX_SHARED_PROTOCOL_IPC_DEBUG_HPP
