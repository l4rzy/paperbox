// SPDX-FileCopyrightText: 2026 l4rzy <me@23ro.org>
// SPDX-License-Identifier: GPL-3.0-or-later

#include "host/transport/worker_session.hpp"
#include "host/signing/signing.hpp"
#include "internal/logging/logging.hpp"
#include "internal/protocol/ipc_debug.hpp"
#include "internal/protocol/validation.hpp"
#include "internal/protocol/zpp_codec.hpp"

#include <algorithm>
#include <utility>

namespace paperbox::host {

using namespace ::paperbox::model;
using namespace ::paperbox::internal::protocol;
namespace timeout = ::paperbox::internal::ipc::timeout;

// =============================================================================
// Digital Signing
// =============================================================================

SignResponse WorkerSession::signToFile(SignRequest request, SigningProvider provider,
                                       const std::filesystem::path& target)
{
    auto file = OutputFile::create(target);
    if (!file)
        return {SigningResult::WriteFailed, "could not create signing output"};
    const auto transfer = m_nextTransfer++;
    request.file.transferId = transfer;
    if (!isValidSignRequest(request))
        return {SigningResult::GenericError, "invalid signing request"};
    std::string error;
    if (!m_fd.send(transfer, file->descriptor(), &error))
        return {SigningResult::WriteFailed, error};
    m_signingProvider = std::move(provider);
    auto response = call(std::move(request));
    m_signingProvider = {};
    if (!response || response->error)
        return {SigningResult::GenericError,
                response && response->error ? response->error->message : "worker failed to sign"};
    const auto* result = std::get_if<SignResponse>(&response->payload);
    if (!result)
        return {SigningResult::GenericError, "worker returned an invalid signing response"};
    if (result->result != SigningResult::Success)
        return *result;
    if (!file->commit())
        return {SigningResult::WriteFailed, "could not finalize signing output"};
    return *result;
}

bool WorkerSession::handleSignInput(const SignInput& input, std::string* error,
                                    std::chrono::steady_clock::time_point deadline)
{
    if (!m_inFlight) {
        if (error)
            *error = "unauthorized signing notification";
        return false;
    }
    deadline =
        std::min(deadline, std::chrono::steady_clock::now() + std::chrono::milliseconds(timeout::SignRoundTripMs));
    auto reply = createSignReply(m_signingAuthorization, input, std::move(m_signingProvider), deadline, error);
    if (!reply)
        return false;
    RequestMessage replyMessage{m_nextId++, std::move(*reply)};
    PAPERBOX_LOG(debug, "Host -> Worker", ::paperbox::internal::ipc::debug::request(replyMessage, true));
    std::string e;
    const auto remaining =
        std::chrono::duration_cast<std::chrono::milliseconds>(deadline - std::chrono::steady_clock::now()).count();
    if (remaining <= 0) {
        if (error)
            *error = "sign reply timed out";
        return false;
    }
    if (!::paperbox::internal::ipc::zpp_codec::writeMessage(m_ctrl, replyMessage, static_cast<int>(remaining), &e,
                                                            "host")) {
        if (error)
            *error = "sign reply write failed: " + e;
        return false;
    }
    return true;
}

} // namespace paperbox::host
