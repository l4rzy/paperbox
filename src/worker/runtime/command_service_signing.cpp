// SPDX-FileCopyrightText: 2026 l4rzy <me@23ro.org>
// SPDX-License-Identifier: GPL-3.0-or-later

#include "internal/logging/logging.hpp"
#include "internal/protocol/zpp_codec.hpp"
#include "runtime/command_service.hpp"
#include "runtime/response.hpp"
#include "sys/sys.hpp"

#include <chrono>
#include <utility>

namespace paperbox::worker::runtime {

using namespace ::paperbox::model;
using namespace ::paperbox::internal::protocol;
namespace zpp_codec = ::paperbox::internal::ipc::zpp_codec;

// =============================================================================
// Digital Signatures & Synchronous IPC Callback Loop
// =============================================================================

ResponseMessage CommandService::signFdResponse(const RequestMessage& request, const SignRequest& sign, int fd)
{
    sys::FileDescriptor ownedFd(fd);
    if (!m_session.controlChannel) {
        return failure(request.id, ErrorCode::Unavailable, "sign", "control socket unavailable");
    }

    if (!m_document || sign.options.page >= m_document->pageCount())
        return failure(request.id, ErrorCode::InvalidRequest, "sign", "invalid page");

    // CMS signature callback bridging MuPDF signer to plugin NSS crypto engine.
    auto callback = [this, jobId = request.id](const std::array<std::uint8_t, 32>& digest,
                                               const std::string& nickname) {
        return requestCmsSignature({ jobId, std::to_string(jobId), { nickname, digest } });
    };

    std::string error;
    SigningResult signingResult;
    if (!m_document->signFd(sign.options, std::move(callback), ownedFd.release(), &signingResult, &error)) {

        SigningResult resultStatus = SigningResult::GenericError;
        if (signingResult != SigningResult::GenericError) {
            resultStatus = signingResult;
        } else if (error == "signature field is already signed") {
            resultStatus = SigningResult::FieldAlreadySigned;
        }

        return success(request.id, SignResponse { resultStatus, error });
    }

    return success(request.id, SignResponse { });
}

CmsResult CommandService::requestCmsSignature(const SignInput& input)
{
    std::string error;

    // The signer callback is synchronous: unrelated requests are deferred so
    // the control channel remains ordered while the parent produces CMS bytes.
    if (!zpp_codec::writeMessage(*m_session.controlChannel,
                                 NotificationMessage { input },
                                 ::paperbox::internal::ipc::timeout::SignRoundTripMs,
                                 &error,
                                 "worker")) {
        return { SigningResult::GenericError, error, { } };
    }

    const auto deadline = std::chrono::steady_clock::now()
        + std::chrono::milliseconds(::paperbox::internal::ipc::timeout::SignRoundTripMs);
    for (;;) {
        const auto remaining =
            std::chrono::duration_cast<std::chrono::milliseconds>(deadline - std::chrono::steady_clock::now()).count();
        if (remaining <= 0)
            return { SigningResult::GenericError, "signing timed out", { } };

        std::vector<std::byte> raw;
        if (!readFrame(*m_session.controlChannel, &raw, static_cast<int>(remaining), &error))
            return { SigningResult::GenericError, error, { } };

        RequestMessage incoming;
        if (!zpp_codec::decode(raw, &incoming, &error))
            return { SigningResult::GenericError, error, { } };

        if (auto* reply = std::get_if<SignReply>(&incoming.payload)) {
            if (reply->jobId != input.jobId || reply->nonce != input.nonce) {
                PAPERBOX_LOG(critical,
                             "paperbox::worker",
                             "signing protocol violation: expected jobId=" + std::to_string(input.jobId)
                                 + " nonce=" + input.nonce + " but received jobId=" + std::to_string(reply->jobId)
                                 + " nonce=" + reply->nonce + "; requesting session disconnect");
                m_disconnectRequested = true;
                return { SigningResult::GenericError, "signing protocol violation: mismatched jobId or nonce", { } };
            }
            return std::move(reply->outcome);
        }
        if (!deferIncoming(std::move(raw))) {
            PAPERBOX_LOG(
                critical, "paperbox::worker", "deferred request queue overflow; requesting session disconnect");
            m_disconnectRequested = true;
            return { SigningResult::GenericError, "deferred request queue is full", { } };
        }
    }
}

} // namespace paperbox::worker::runtime
