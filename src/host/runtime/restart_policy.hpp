// SPDX-FileCopyrightText: 2026 l4rzy <me@23ro.org>
// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef PAPERBOX_HOST_RESTART_POLICY_HPP
#define PAPERBOX_HOST_RESTART_POLICY_HPP
#include <chrono>
#include <deque>
#include <optional>
#include <paperbox/client.hpp>

namespace paperbox::host {

/// I/O-thread policy. Explicit monotonic timestamps keep budget decisions pure.
class RestartPolicy {
  public:
    using Clock = std::chrono::steady_clock;

    void reset()
    {
        m_attempts = 0;
        m_times.clear();
        m_disabled = false;
    }

    void disable() { m_disabled = true; }

    std::optional<std::chrono::milliseconds> nextDelay(Clock::time_point now)
    {
        prune(now);
        if (m_disabled || m_attempts >= 3 || m_times.size() >= 2) {
            m_disabled = true;
            return std::nullopt;
        }
        constexpr int delays[]{250, 500, 1000};
        return std::chrono::milliseconds(delays[m_attempts++]);
    }

    void recordRestart(Clock::time_point now)
    {
        prune(now);
        m_times.push_back(now);
        m_attempts = 0;
    }

  private:
    void prune(Clock::time_point now)
    {
        while (!m_times.empty() && m_times.front() <= now - std::chrono::seconds(5))
            m_times.pop_front();
    }

    int m_attempts = 0;
    bool m_disabled = false;
    std::deque<Clock::time_point> m_times;
};

} // namespace paperbox::host
#endif
