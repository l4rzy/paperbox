// SPDX-FileCopyrightText: 2026 l4rzy <me@23ro.org>
// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef PAPERBOX_HOST_WORKER_CONNECTION_HPP
#define PAPERBOX_HOST_WORKER_CONNECTION_HPP

#include "host/runtime/restart_policy.hpp"
#include "host/transport/worker_session.hpp"
#include "internal/protocol/types.hpp"
#include <condition_variable>
#include <deque>
#include <future>
#include <thread>
#include <type_traits>

namespace paperbox::host {

/// Native serialized execution; no consumer event loop is required. Ordinary
/// events are owned values. A wakeup may only schedule delivery, never reenter.
class WorkerConnection {
public:
    explicit WorkerConnection(bool automaticRecovery = false);
    ~WorkerConnection();
    WorkerConnection(const WorkerConnection&) = delete;
    WorkerConnection& operator=(const WorkerConnection&) = delete;
    Result<void> start(LaunchOptions options);
    void stop();
    /// Nonblocking scheduling hook; replacement waits for any active hook.
    void setEventWakeup(std::function<void()> wakeup);
    /// The queue holds at most 256 events/64 MiB; overflow fails the session.
    std::deque<Event> takeEvents();
    std::optional<Event> waitEvent(std::chrono::milliseconds timeout);

    std::uint64_t documentEpoch() const noexcept { return m_session.documentEpoch(); }

    State state() const noexcept { return m_state.load(); }

    std::uint64_t restartCount() const noexcept { return m_restartCount.load(); }

    ::paperbox::internal::protocol::PingResponse workerInfo() const;
    void commitSessionReady();
    void commitSessionFailed();

    // Internal execution surface for the typed facade and protocol tests.
    template <class Fn, class Result = std::invoke_result_t<Fn, WorkerSession&>> Result invoke(Fn&& fn)
    {
        return invoke(std::forward<Fn>(fn), [] { return Result { }; });
    }

    template <class Fn, class Reject> auto invoke(Fn&& fn, Reject reject)
    {
        return submit(std::forward<Fn>(fn), std::move(reject), false);
    }

    template <class Fn, class Reject> auto enqueue(Fn&& fn, Reject reject, std::function<void()> completed)
    {
        return submitAsync(std::forward<Fn>(fn), std::move(reject), false, false, std::move(completed));
    }

private:
    struct Wakeup;

    template <class Fn, class Reject> auto submit(Fn&& fn, Reject reject, bool control, bool stopBarrier = false)
    {
        return submitAsync(std::forward<Fn>(fn), std::move(reject), control, stopBarrier, { }).get();
    }

    template <class Fn, class Reject, class Result = std::invoke_result_t<Fn, WorkerSession&>>
    std::shared_ptr<std::packaged_task<Result()>>
    createTask(std::uint64_t generation, bool control, bool stopBarrier, Fn&& fn, Reject reject)
    {
        return std::make_shared<std::packaged_task<Result()>>(
            [this, generation, control, stopBarrier, fn = std::forward<Fn>(fn), reject = std::move(reject)]() mutable
                -> Result {
                {
                    const std::lock_guard policy(m_commandsMutex);
                    if ((!stopBarrier && generation != m_generation) || (!control && m_stopping.load()))
                        return reject();
                }
                return fn(m_session);
            });
    }

    template <class Fn, class Reject, class Result = std::invoke_result_t<Fn, WorkerSession&>>
    std::future<Result>
    submitAsync(Fn&& fn, Reject reject, bool control, bool stopBarrier, std::function<void()> completed)
    {
        std::future<Result> result;
        {
            const std::lock_guard lock(m_commandsMutex);
            if (std::this_thread::get_id() == m_thread.get_id() || m_quitting
                || (m_commands.size() >= 256 && !stopBarrier) || (!control && m_stopping.load())) {
                std::promise<Result> rejected;
                rejected.set_value(reject());
                return rejected.get_future();
            }
            auto task = createTask(m_generation, control, stopBarrier, std::forward<Fn>(fn), std::move(reject));
            result = task->get_future();
            m_commands.emplace_back([task, completed = std::move(completed)] {
                (*task)();
                if (completed)
                    completed();
            });
        }
        wake();
        return result;
    }

    void onSessionEvent(Event event);
    void scheduleRestart();
    void serviceRestart();
    void clearEvents();
    void publishInfo(::paperbox::internal::protocol::PingResponse info);
    const bool m_automaticRecovery;
    RestartPolicy m_restartPolicy;
    LaunchOptions m_launchOptions;
    std::optional<std::chrono::steady_clock::time_point> m_restartAt;
    std::atomic<State> m_state { State::Stopped };
    std::atomic<std::uint64_t> m_restartCount { 0 };
    mutable std::mutex m_infoMutex;
    ::paperbox::internal::protocol::PingResponse m_info;
    void run();
    void wake();
    void pushEvent(Event event);
    std::shared_ptr<Wakeup> m_wakeup;
    std::atomic<bool> m_stopping { true };
    std::mutex m_commandsMutex;
    std::mutex m_startMutex;
    std::mutex m_stopMutex;
    std::deque<std::function<void()>> m_commands;
    std::uint64_t m_generation = 0;
    bool m_quitting = false;
    std::mutex m_eventsMutex;
    std::condition_variable m_eventsReady;
    std::deque<Event> m_events;
    std::size_t m_eventBytes = 0;
    std::function<void()> m_eventWakeup;
    std::atomic<bool> m_eventOverflow { false };
    bool m_terminal = false;
    WorkerSession m_session;
    std::thread m_thread;
};

} // namespace paperbox::host
#endif
