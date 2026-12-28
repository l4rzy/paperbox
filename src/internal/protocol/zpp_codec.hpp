// SPDX-FileCopyrightText: 2026 l4rzy <me@23ro.org>
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef PAPERBOX_SHARED_PROTOCOL_ZPP_CODEC_HPP
#define PAPERBOX_SHARED_PROTOCOL_ZPP_CODEC_HPP

#include "internal/protocol/types.hpp"
#include <cstddef>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "internal/transport/ctrl_channel.hpp"

namespace paperbox::internal::ipc::zpp_codec {

/// Distinguishes serialization failures from control messages that exceed the IPC limit.
enum class EncodeError {
    None, ///< Encoding succeeded or no error has been reported yet.
    Serialization, ///< The message could not be serialized.
    ControlMessageLimit, ///< The encoded message exceeds the control-message limit.
};

/// Encodes one complete protocol message, including its wire envelope.
///
/// The returned bytes are the protocol payload passed to CtrlChannel, while
/// CtrlChannel supplies the outer length prefix. On failure, `error` receives
/// a diagnostic and `errorCode` identifies whether the control-message limit was hit.
std::optional<std::vector<std::byte>> encode(const ::paperbox::internal::protocol::RequestMessage& value,
                                             std::string* error = nullptr,
                                             EncodeError* errorCode = nullptr);
std::optional<std::vector<std::byte>> encode(const ::paperbox::internal::protocol::ResponseMessage& value,
                                             std::string* error = nullptr,
                                             EncodeError* errorCode = nullptr);
std::optional<std::vector<std::byte>> encode(const ::paperbox::internal::protocol::NotificationMessage& value,
                                             std::string* error = nullptr,
                                             EncodeError* errorCode = nullptr);

/// Decodes a complete protocol payload without modifying `value` on failure.
///
/// Decoding validates the wire envelope, rejects trailing bytes, applies the
/// message invariants, and bounds allocations before publishing the result.
bool decode(std::span<const std::byte> bytes,
            ::paperbox::internal::protocol::RequestMessage* value,
            std::string* error = nullptr);
bool decode(std::span<const std::byte> bytes,
            ::paperbox::internal::protocol::ResponseMessage* value,
            std::string* error = nullptr);
bool decode(std::span<const std::byte> bytes,
            ::paperbox::internal::protocol::NotificationMessage* value,
            std::string* error = nullptr);

/// Encodes and sends one framed message through the control channel.
///
/// `debugSide`, when non-empty, is used only as a logging label; message
/// contents are not logged by this codec.
bool writeMessage(CtrlChannel& channel,
                  const ::paperbox::internal::protocol::RequestMessage& value,
                  int timeoutMs,
                  std::string* error = nullptr,
                  std::string_view debugSide = { });
bool writeMessage(CtrlChannel& channel,
                  const ::paperbox::internal::protocol::ResponseMessage& value,
                  int timeoutMs,
                  std::string* error = nullptr,
                  std::string_view debugSide = { });
bool writeMessage(CtrlChannel& channel,
                  const ::paperbox::internal::protocol::NotificationMessage& value,
                  int timeoutMs,
                  std::string* error = nullptr,
                  std::string_view debugSide = { });

/// Reads one framed message from the control channel and decodes its type.
///
/// The destination is unchanged if transport, decoding, validation, or
/// protocol-envelope checks fail.
bool readMessage(CtrlChannel& channel,
                 ::paperbox::internal::protocol::RequestMessage* value,
                 int timeoutMs,
                 std::string* error = nullptr,
                 std::string_view debugSide = { });
bool readMessage(CtrlChannel& channel,
                 ::paperbox::internal::protocol::ResponseMessage* value,
                 int timeoutMs,
                 std::string* error = nullptr,
                 std::string_view debugSide = { });
bool readMessage(CtrlChannel& channel,
                 ::paperbox::internal::protocol::NotificationMessage* value,
                 int timeoutMs,
                 std::string* error = nullptr,
                 std::string_view debugSide = { });

} // namespace paperbox::internal::ipc::zpp_codec

#endif // PAPERBOX_SHARED_PROTOCOL_ZPP_CODEC_HPP
