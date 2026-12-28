// SPDX-FileCopyrightText: 2026 l4rzy <me@23ro.org>
// SPDX-License-Identifier: GPL-3.0-or-later

#include "runtime/worker_server.hpp"
#include "internal/protocol/types.hpp"

#include <algorithm>
#include <cerrno>
#include <chrono>
#include <cstring>
#include <poll.h>
#include <type_traits>
#include <unistd.h>

#include "internal/logging/logging.hpp"
#include "internal/protocol/ipc_debug.hpp"
#include "internal/protocol/zpp_codec.hpp"
#include "internal/transport/poll.hpp"
#include "sys/operation_budget.hpp"
#include "sys/sys.hpp"

using namespace paperbox;

namespace paperbox::worker::runtime {

namespace zpp_codec = ::paperbox::internal::ipc::zpp_codec;
using ::paperbox::internal::ipc::CtrlChannel;
using ::paperbox::internal::ipc::FdChannel;
using ::paperbox::internal::ipc::MonotonicDeadline;
using ::paperbox::internal::ipc::PollLoop;
namespace timeout = ::paperbox::internal::ipc::timeout;
using ::paperbox::internal::protocol::NotificationMessage;
using ::paperbox::internal::protocol::RequestMessage;
using ::paperbox::internal::protocol::ResponseMessage;

namespace {

constexpr int AcceptTimeoutMs = 1000;

} // namespace

bool requiresOperationBudget(const ::paperbox::internal::protocol::RequestPayload& payload) noexcept
{
    using namespace ::paperbox::internal::protocol;
    return std::visit(
        [](const auto& value) -> bool {
            using T = std::decay_t<decltype(value)>;
            if constexpr (std::is_same_v<T, ExportRequest>)
                return !value.asynchronous;
            // Background OCR and async export jobs own their own budgets.
            constexpr bool trivial = std::is_same_v<T, PingRequest> || std::is_same_v<T, ReleaseFrameSlotRequest>
                || std::is_same_v<T, OcrPageRequest> || std::is_same_v<T, OcrResultRequest>
                || std::is_same_v<T, CancelOcrJobsRequest> || std::is_same_v<T, OutputFormatsRequest>
                || std::is_same_v<T, SignReply>;
            return !trivial;
        },
        payload);
}

// =============================================================================
// Construction & Socket Listening
// =============================================================================

WorkerServer::WorkerServer(std::string socketPath,
                           FdChannel* fdChannel,
                           sandbox::Status sandbox,
                           std::int64_t expectedPluginPid,
                           std::vector<std::string> tessDataDirectories)
    : m_socketPath(std::move(socketPath))
    , m_expectedPluginPid(expectedPluginPid)
    , m_fdChannel(fdChannel)
    , m_sandbox(std::move(sandbox))
    , m_tessDataDirectories(std::move(tessDataDirectories))
{
}

WorkerServer::~WorkerServer()
{
    disconnectClient();
}

bool WorkerServer::listen(std::string* error)
{
    return m_server.listen(m_socketPath, error);
}

void WorkerServer::setSandboxStatus(sandbox::Status sandbox)
{
    m_sandbox = std::move(sandbox);
}

// =============================================================================
// Client Connection & Session Management
// =============================================================================

// Each connection gets a fresh CommandService, so a newly connected plugin
// always starts with an empty document and annotation state; the sandbox
// status and FD channel are wired in at connect time.
bool WorkerServer::acceptClient(std::string* error, ::paperbox::internal::ipc::IoResult* result)
{
    auto client = m_server.accept(m_expectedPluginPid, AcceptTimeoutMs, error, result);
    if (!client.valid())
        return false;

    m_client = std::make_unique<CtrlChannel>(std::move(client));
    m_commandService = std::make_unique<CommandService>(SessionContext {
        .sandbox = m_sandbox,
        .fdChannel = m_fdChannel,
        .controlChannel = m_client.get(),
        .tessDataDirectories = m_tessDataDirectories,
    });
    return true;
}

void WorkerServer::disconnectClient()
{
    const sys::OperationBudget budget;
    m_commandService.reset();
    m_client.reset();
}

// =============================================================================
// Frame Processing & Response Writing
// =============================================================================

bool WorkerServer::writeResponse(const ResponseMessage& response, std::string* error)
{
    std::string encodeError;
    zpp_codec::EncodeError encodeErrorCode = zpp_codec::EncodeError::None;
    const auto data = zpp_codec::encode(response, &encodeError, &encodeErrorCode);
    if (!data) {
        if (encodeErrorCode != zpp_codec::EncodeError::ControlMessageLimit) {
            if (error)
                *error = std::move(encodeError);
            return false;
        }

        ResponseMessage limitResponse { response.id, std::monostate { }, std::nullopt };
        if (const auto* render = std::get_if<::paperbox::internal::protocol::RenderResponse>(&response.payload);
            render && render->links) {
            // Optional links must not discard an already-published image frame.
            limitResponse.payload = ::paperbox::internal::protocol::RenderResponse {
                render->frame,
                ::paperbox::model::RenderLinks {
                    render->links->generation, { }, "resource limit: render links exceed control message" }
            };
        } else {
            // Preserve the request ID so the plugin receives a terminal response.
            limitResponse.error = ::paperbox::internal::protocol::Error { ::paperbox::model::ErrorCode::ResourceLimit,
                                                                          "response",
                                                                          "response exceeds control-message limit" };
        }
        if (error)
            error->clear();
        return zpp_codec::writeMessage(*m_client, limitResponse, timeout::ControlWriteMs, error, "worker");
    }

    PAPERBOX_LOG(debug, "worker", std::string("write frame bytes=") + std::to_string(data->size()));
    return ::paperbox::internal::ipc::writeFrame(*m_client, *data, timeout::ControlWriteMs, error);
}

bool WorkerServer::processFrame(std::string* error, std::optional<std::vector<std::byte>> deferred)
{
    // Step 1: Decode incoming request frame.
    // Frames buffered by a nested operation (e.g. the sign round trip) were
    // already received in order, so dispatch them before reading anything new.
    RequestMessage request;
    if (deferred) {
        if (!zpp_codec::decode(*deferred, &request, error))
            return false;
    } else if (!zpp_codec::readMessage(*m_client, &request, timeout::ControlReadMs, error, "worker")) {
        return false;
    }

#ifdef PAPERBOX_DEBUG_ENABLED
    PAPERBOX_LOG(debug, "Worker <- Plugin", ::paperbox::internal::ipc::debug::request(request, true));
    const auto started = std::chrono::steady_clock::now();
#endif

    // Step 2: Route request to CommandService for document engine execution.
    // Only engine-touching operations pay for the hard CPU/elapsed timer.
    const auto dispatch = [&]() -> ResponseMessage {
        if (!requiresOperationBudget(request.payload))
            return m_commandService->dispatch(request);
        const sys::OperationBudget budget;
        return m_commandService->dispatch(request);
    };
    const ResponseMessage response = dispatch();

    if (m_commandService->disconnectRequested()) {
        if (error)
            *error = "command service requested session disconnect";
        return false;
    }

#ifdef PAPERBOX_DEBUG_ENABLED
    PAPERBOX_LOG(debug,
                 "Worker -> Plugin",
                 ::paperbox::internal::ipc::debug::response(response, true) + " elapsedMs="
                     + std::to_string(std::chrono::duration_cast<std::chrono::milliseconds>(
                                          std::chrono::steady_clock::now() - started)
                                          .count()));
#endif

    // Step 3: Serialize and transmit the response back to the plugin host
    if (!writeResponse(response, error)) {
        PAPERBOX_LOG(
            warning, "paperbox::worker", std::string("response write failed: ") + (error ? *error : "unknown error"));
        return false;
    }

    return true;
}

// =============================================================================
// Asynchronous Notification Flushing
// =============================================================================

bool WorkerServer::writeOcrNotifications(std::string* error)
{
    // Drain all queued completion events from the background OCR thread pool
    for (const auto& notification : m_commandService->drainOcrNotifications()) {
        const NotificationMessage message { notification };

        PAPERBOX_LOG(debug, "Worker -> Plugin", ::paperbox::internal::ipc::debug::notification(message, true));
        if (!zpp_codec::writeMessage(*m_client, message, timeout::ControlWriteMs, error, "worker")) {
            PAPERBOX_LOG(warning,
                         "paperbox::worker",
                         std::string("notification write failed: ") + (error ? *error : "unknown error"));
            return false;
        }
    }

    return true;
}

bool WorkerServer::writeExportNotifications(std::string* error)
{
    for (const auto& notification : m_commandService->drainExportNotifications()) {
        const NotificationMessage message { notification };

        PAPERBOX_LOG(debug, "Worker -> Plugin", ::paperbox::internal::ipc::debug::notification(message, true));
        if (!zpp_codec::writeMessage(*m_client, message, timeout::ControlWriteMs, error, "worker")) {
            PAPERBOX_LOG(warning,
                         "paperbox::worker",
                         std::string("notification write failed: ") + (error ? *error : "unknown error"));
            return false;
        }
    }

    return true;
}

bool WorkerServer::writePageLinks(std::string* error)
{
    // CommandService advances one page at a time. It returns a notification only
    // after the current generation completes or encounters a terminal error.
    auto notification = m_commandService->processPageLinks();
    if (!notification)
        return true;

    const auto generation = notification->generation;
    const NotificationMessage message { std::move(*notification) };
    PAPERBOX_LOG(debug, "Worker -> Plugin", ::paperbox::internal::ipc::debug::notification(message, true));
    zpp_codec::EncodeError encodeError = zpp_codec::EncodeError::None;
    std::string serializationError;
    const auto data = zpp_codec::encode(message, &serializationError, &encodeError);
    if (!data && encodeError == zpp_codec::EncodeError::ControlMessageLimit) {
        m_commandService->cancelPageLinks();
        const NotificationMessage limitMessage { ::paperbox::internal::protocol::PageLinksNotification {
            generation,
            { },
            true,
            "page-link notification exceeds control-message limit",
        } };
        return zpp_codec::writeMessage(*m_client, limitMessage, timeout::ControlWriteMs, error, "worker");
    }
    if (!data) {
        if (error)
            *error = std::move(serializationError);
        return false;
    }
    if (!::paperbox::internal::ipc::writeFrame(*m_client, *data, timeout::ControlWriteMs, error)) {
        PAPERBOX_LOG(warning,
                     "paperbox::worker",
                     std::string("page-link notification write failed: ") + (error ? *error : "unknown error"));
        return false;
    }
    return true;
}

// =============================================================================
// Main Event Loop
// =============================================================================

// Fuses the control socket with the OCR completion eventfd into one PollLoop, so
// notifications can be flushed while idle; accept timeouts are a retry signal,
// not an error.
int WorkerServer::run(std::string* error)
{
    std::chrono::milliseconds idleDuration { 0 };
    for (;;) {
        // Step 1: Ensure active client connection
        if (!m_client) {
            std::string acceptError;
            ::paperbox::internal::ipc::IoResult ioResult = ::paperbox::internal::ipc::IoResult::Complete;
            if (!acceptClient(&acceptError, &ioResult)) {
                if (ioResult == ::paperbox::internal::ipc::IoResult::Timeout)
                    continue;
                if (error)
                    *error = std::move(acceptError);
                return 1;
            }
            PAPERBOX_LOG(debug, "paperbox::worker", "authenticated plugin connected");
        }

        // Step 2: Dispatch any deferred requests captured during synchronous nested sub-calls
        // Never block in poll while frames buffered during a nested operation
        // still need dispatching; process them in receive order first.
        if (auto deferred = m_commandService->takeDeferredIncoming()) {
            std::string frameError;
            if (!processFrame(&frameError, std::move(deferred))) {
                PAPERBOX_LOG(warning, "paperbox::worker", std::string("control frame failed: ") + frameError);
                disconnectClient();
                return 0;
            }
            continue;
        }

        bool disconnected = false;

        // Step 3: Configure PollLoop with control socket and OCR eventfd
        if (m_commandService->hasPendingPageLinks()) {
            std::string notificationError;
            if (!writePageLinks(&notificationError)) {
                disconnectClient();
                return 0;
            }
        }

        PollLoop loop;

        loop.watch(m_client->fd(), POLLIN | POLLERR | POLLHUP, [&](short revents) {
            if (revents & POLLIN) {
                std::string frameError;
                if (!processFrame(&frameError)) {
                    PAPERBOX_LOG(warning, "paperbox::worker", std::string("control frame failed: ") + frameError);
                    disconnected = true;
                }
            } else if (revents & (POLLERR | POLLHUP | POLLNVAL)) {
                disconnected = true;
            }
        });

        if (m_commandService->ocrCompletionFd() >= 0) {
            loop.watch(m_commandService->ocrCompletionFd(), POLLIN, [&](short revents) {
                if (revents & POLLIN) {
                    std::string notificationError;
                    if (!writeOcrNotifications(&notificationError)) {
                        disconnected = true;
                    }
                }
            });
        }

        if (m_commandService->exportCompletionFd() >= 0) {
            // Wake for phase changes; drain alongside periodic progress below.
            loop.watch(m_commandService->exportCompletionFd(), POLLIN, [](short) { });
        }

        // Step 4: Run single poll cycle. Idle polls time out so accumulated
        // render pressure can trim between user-visible bursts, never on
        // the hot path. The quantum follows the configured idle
        // trim, which can change live via SettingsRequest.
        const auto pollStart = std::chrono::steady_clock::now();
        const int idlePollMs = m_commandService->idleTrimPollMs();
        const int pollMs = m_commandService->hasActiveExport() ? std::min(idlePollMs, 2000) : idlePollMs;
        auto deadline = m_commandService->hasPendingPageLinks() ? MonotonicDeadline::fromMilliseconds(0)
                                                                : MonotonicDeadline::fromMilliseconds(pollMs);
        const int ready = loop.runOnce(deadline, error);
        if (ready < 0) {
            return 1;
        }
        // Sample the latest count without waking the loop for each page.
        // Phase changes wake this same path immediately.
        if (!disconnected && !writeExportNotifications(error))
            disconnected = true;
        if (ready == 0 && !m_commandService->hasPendingPageLinks()) {
            // Sampling wakes must not prevent the normal idle-trim threshold
            // from being reached when it exceeds the two-second poll interval.
            idleDuration += std::chrono::ceil<std::chrono::milliseconds>(std::chrono::steady_clock::now() - pollStart);
            m_commandService->maybeIdleTrim(idleDuration);
        } else {
            idleDuration = std::chrono::milliseconds { 0 };
        }

        // Step 5: Handle session termination
        if (disconnected) {
            disconnectClient();
            return 0;
        }
    }
}

} // namespace paperbox::worker::runtime
