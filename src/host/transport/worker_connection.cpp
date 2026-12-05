// SPDX-FileCopyrightText: 2026 l4rzy <me@23ro.org>
// SPDX-License-Identifier: GPL-3.0-or-later
#include "host/transport/worker_connection.hpp"
#include "internal/protocol/types.hpp"
#include <algorithm>
#include <cerrno>
#include <poll.h>
#include <stdexcept>
#include <sys/eventfd.h>
#include <unistd.h>

namespace paperbox::host {
namespace {

std::size_t eventBytes(const Event& event)
{
    return sizeof(Event) + std::visit(
                               [](const auto& value) -> std::size_t {
                                   using T = std::decay_t<decltype(value)>;
                                   if constexpr (std::is_same_v<T, signal::OperationFailedEvent>)
                                       return value.message.capacity();
                                   if constexpr (std::is_same_v<T, signal::ExportProgressEvent>)
                                       return value.error.capacity();
                                   if constexpr (std::is_same_v<T, signal::PageLinksReadyEvent>) {
                                       std::size_t size = value.error.capacity() +
                                                          value.pages.capacity() * sizeof(::paperbox::model::PageLinks);
                                       for (const auto& page : value.pages) {
                                           size += page.links.capacity() * sizeof(::paperbox::model::Link);
                                           for (const auto& link : page.links)
                                               size += link.target.uri.capacity();
                                       }
                                       return size;
                                   }
                                   return 0;
                               },
                               event);
}

} // namespace

struct WorkerConnection::Wakeup {
    ::paperbox::FileDescriptor descriptor{::eventfd(0, EFD_NONBLOCK | EFD_CLOEXEC)};

    void notify() const
    {
        const std::uint64_t one = 1;
        while (::write(descriptor.get(), &one, sizeof(one)) < 0 && errno == EINTR) {
        }
    }

    void drain() const
    {
        std::uint64_t count;
        while (::read(descriptor.get(), &count, sizeof(count)) < 0 && errno == EINTR) {
        }
    }
};

WorkerConnection::WorkerConnection(bool automaticRecovery)
    : m_automaticRecovery(automaticRecovery), m_wakeup(std::make_shared<Wakeup>()),
      m_session([this](Event event) { onSessionEvent(std::move(event)); }, [wake = m_wakeup] { wake->notify(); },
                &m_stopping)
{
    if (!m_wakeup->descriptor)
        throw std::runtime_error("could not create host wakeup descriptor");
    m_thread = std::thread([this] { run(); });
}

WorkerConnection::~WorkerConnection()
{
    setEventWakeup({});
    stop();
    {
        const std::lock_guard lock(m_commandsMutex);
        m_quitting = true;
    }
    wake();
    m_thread.join();
}

void WorkerConnection::wake() { m_wakeup->notify(); }

Result<void> WorkerConnection::start(LaunchOptions options)
{
    if (std::this_thread::get_id() == m_thread.get_id())
        return std::unexpected(
            OperationError{model::ErrorCode::InvalidRequest, "cannot start a worker on its I/O thread"});
    const std::lock_guard startLock(m_startMutex);
    std::uint64_t generation;
    {
        const std::lock_guard lock(m_commandsMutex);
        generation = ++m_generation;
        m_stopping = true;
    }
    m_session.interrupt();
    const auto interrupted = [] {
        return std::unexpected(OperationError{model::ErrorCode::Cancelled, "worker startup was interrupted"});
    };
    return submit(
        [this, generation, options = std::move(options), interrupted](WorkerSession& session) -> Result<void> {
            {
                const std::lock_guard lock(m_commandsMutex);
                if (generation != m_generation)
                    return interrupted();
                m_stopping = false;
            }
            {
                const std::lock_guard lock(m_eventsMutex);
                m_terminal = false;
                m_eventOverflow = false;
                m_events.clear();
                m_eventBytes = 0;
            }
            m_restartPolicy.reset();
            m_restartAt.reset();
            m_launchOptions = options;
            m_state = State::Stopped;
            publishInfo({});
            auto started = session.start(options);
            // stop() may have interrupted startup before its control barrier runs.
            if (m_stopping.load()) {
                session.stop();
                return interrupted();
            }
            if (!started)
                return std::unexpected(std::move(started.error()));
            publishInfo(std::move(*started));
            m_state = State::Ready;
            return {};
        },
        interrupted, true, true);
}

void WorkerConnection::stop()
{
    if (std::this_thread::get_id() == m_thread.get_id())
        return;
    const std::lock_guard stopLock(m_stopMutex);
    {
        const std::lock_guard lock(m_commandsMutex);
        ++m_generation;
        m_stopping = true;
    }
    m_session.interrupt();
    // A control command bypasses the stop gate; preceding queued calls fail
    // their generation check, and the active exchange is woken by shutdown().
    // The serialized stop barrier also reserves a slot when the queue is full.
    submit(
        [this](WorkerSession& session) {
            m_stopping = true;
            m_restartAt.reset();
            m_restartPolicy.disable();
            session.stop();
            publishInfo({});
            m_state = State::Stopped;
            clearEvents();
            return true;
        },
        [] { return false; }, true, true);
    m_eventsReady.notify_all();
}

void WorkerConnection::setEventWakeup(std::function<void()> wakeup)
{
    const std::lock_guard lock(m_eventsMutex);
    m_eventWakeup = std::move(wakeup);
}

void WorkerConnection::pushEvent(Event event)
{
    const std::lock_guard lock(m_eventsMutex);
    if (m_terminal)
        return;
    const bool empty = m_events.empty();
    const auto bytes = eventBytes(event);
    constexpr std::size_t Budget = 64 * 1024 * 1024;
    if (m_events.size() >= 256 || bytes > Budget - m_eventBytes) {
        m_events.clear();
        m_eventBytes = 0;
        m_events.emplace_back(signal::OperationFailedEvent{"worker event queue limit exceeded",
                                                           ::paperbox::model::ErrorCode::ResourceLimit});
        m_events.emplace_back(signal::WorkerUnavailableEvent{});
        m_terminal = true;
        m_restartPolicy.disable();
        m_restartAt.reset();
        publishInfo({});
        m_state = State::Failed;
        m_eventOverflow = true;
        m_stopping = true;
        // Wake an active exchange as well as the outer loop. A worker flooding
        // inline events must not keep an RPC alive after exhausting the queue.
        m_session.interrupt();
        wake();
    } else {
        m_eventBytes += bytes;
        m_events.push_back(std::move(event));
    }
    m_eventsReady.notify_all();
    if ((empty || m_terminal) && m_eventWakeup)
        m_eventWakeup();
}

std::deque<Event> WorkerConnection::takeEvents()
{
    const std::lock_guard lock(m_eventsMutex);
    std::deque<Event> result;
    result.swap(m_events);
    m_eventBytes = 0;
    return result;
}

std::optional<Event> WorkerConnection::waitEvent(std::chrono::milliseconds timeout)
{
    std::unique_lock lock(m_eventsMutex);
    m_eventsReady.wait_for(lock, timeout, [this] { return !m_events.empty() || m_stopping.load(); });
    if (m_events.empty())
        return std::nullopt;
    m_eventBytes -= std::min(m_eventBytes, eventBytes(m_events.front()));
    Event result = std::move(m_events.front());
    m_events.pop_front();
    return result;
}

void WorkerConnection::publishInfo(::paperbox::internal::protocol::PingResponse info)
{
    const std::lock_guard lock(m_infoMutex);
    m_info = std::move(info);
}

::paperbox::internal::protocol::PingResponse WorkerConnection::workerInfo() const
{
    const std::lock_guard lock(m_infoMutex);
    return m_info;
}

void WorkerConnection::clearEvents()
{
    const std::lock_guard lock(m_eventsMutex);
    // A completed export (including stop's failure result) still belongs to its
    // caller. Discard lifecycle/document notifications from the stopped session.
    std::erase_if(m_events, [](const Event& event) {
        const auto* progress = std::get_if<signal::ExportProgressEvent>(&event);
        return !progress || !progress->done();
    });
    m_eventBytes = 0;
    for (const auto& event : m_events)
        m_eventBytes += eventBytes(event);
}

void WorkerConnection::onSessionEvent(Event event)
{
    if (std::holds_alternative<signal::WorkerDiedEvent>(event)) {
        publishInfo({});
        m_state = State::Recovering;
        {
            const std::lock_guard lock(m_commandsMutex);
            ++m_generation;
        }
        {
            const std::lock_guard lock(m_eventsMutex);
            std::erase_if(m_events, [](const Event& e) {
                return std::holds_alternative<signal::PageLinksReadyEvent>(e) ||
                       std::holds_alternative<signal::OcrDoneEvent>(e);
            });
            m_eventBytes = 0;
            for (const auto& retained : m_events)
                m_eventBytes += eventBytes(retained);
        }
        pushEvent(std::move(event));
        scheduleRestart();
    } else
        pushEvent(std::move(event));
}

void WorkerConnection::scheduleRestart()
{
    if (!m_automaticRecovery || m_stopping.load() || m_restartAt)
        return;
    if (const auto delay = m_restartPolicy.nextDelay(std::chrono::steady_clock::now()))
        m_restartAt = std::chrono::steady_clock::now() + *delay;
    else {
        m_state = State::Failed;
        pushEvent(signal::WorkerUnavailableEvent{});
    }
}

void WorkerConnection::serviceRestart()
{
    if (!m_restartAt || m_stopping.load() || std::chrono::steady_clock::now() < *m_restartAt)
        return;
    m_restartAt.reset();
    if (auto started = m_session.start(m_launchOptions); started && !m_stopping.load()) {
        publishInfo(std::move(*started));
        m_restartPolicy.recordRestart(std::chrono::steady_clock::now());
        ++m_restartCount;
        m_state = State::Recovering;
        pushEvent(signal::WorkerRestartedEvent{});
    } else
        scheduleRestart();
}

void WorkerConnection::commitSessionReady()
{
    submit(
        [this](WorkerSession&) {
            m_state = State::Ready;
            return true;
        },
        [] { return false; }, true);
}

void WorkerConnection::commitSessionFailed()
{
    submit(
        [this](WorkerSession&) {
            m_state = State::Failed;
            return true;
        },
        [] { return false; }, true);
}

void WorkerConnection::run()
{
    for (;;) {
        std::function<void()> command;
        {
            const std::lock_guard lock(m_commandsMutex);
            if (!m_commands.empty()) {
                command = std::move(m_commands.front());
                m_commands.pop_front();
            } else if (m_quitting)
                break;
        }
        // Releases queued by the previous caller must reach the worker before
        // a new render can choose a reusable slot.
        m_session.service();
        serviceRestart();
        if (command)
            command();
        if (m_eventOverflow.exchange(false)) {
            {
                const std::lock_guard lock(m_commandsMutex);
                ++m_generation;
                m_stopping = true;
            }
            m_session.stop();
        }
        {
            const std::lock_guard lock(m_commandsMutex);
            if (!m_commands.empty() || m_quitting)
                continue;
        }
        pollfd descriptors[]{{m_wakeup->descriptor.get(), POLLIN, 0}, {m_session.controlDescriptor(), POLLIN, 0}};
        int timeout = m_session.pollTimeout();
        if (m_restartAt) {
            const auto remaining =
                std::chrono::duration_cast<std::chrono::milliseconds>(*m_restartAt - std::chrono::steady_clock::now())
                    .count();
            const auto delay = static_cast<int>(std::max<std::int64_t>(remaining, 0));
            timeout = timeout < 0 ? delay : std::min(timeout, delay);
        }
        int result;
        do {
            result = ::poll(descriptors, 2, timeout);
        } while (result < 0 && errno == EINTR);
        if (descriptors[0].revents)
            m_wakeup->drain();
    }
}

} // namespace paperbox::host
