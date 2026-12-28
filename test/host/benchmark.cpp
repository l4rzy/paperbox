// SPDX-FileCopyrightText: 2026 l4rzy <me@23ro.org>
// SPDX-License-Identifier: GPL-3.0-or-later
#include "host/caching/encoding.hpp"
#include "host/transport/worker_connection.hpp"
#include "internal/protocol/types.hpp"
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <poll.h>
#include <stdexcept>
#include <thread>

namespace {

using Clock = std::chrono::steady_clock;
std::atomic<unsigned> pollCalls = 0;
std::uint64_t checksum = 0;

double median(std::vector<double> samples)
{
    std::sort(samples.begin(), samples.end());
    return samples[samples.size() / 2];
}

void benchmarkEncoding()
{
    std::vector<double> samples;
    for (int trial = 0; trial < 31; ++trial) {
        const auto started = Clock::now();
        for (int page = 0; page < 20; ++page) {
            ::paperbox::host::caching::detail::Writer writer(1024 * 1024);
            for (int character = 0; character < 10000; ++character) {
                writer.text("A");
                for (const double coordinate : { .1, .2, .8, .9 })
                    writer.real(coordinate);
            }
            checksum += writer.data().size() + writer.data().back();
        }
        samples.push_back(std::chrono::duration<double, std::micro>(Clock::now() - started).count() / 20);
    }
    std::printf("encoding_us_per_10000_records=%.2f\n", median(std::move(samples)));
}

void benchmarkIdlePolling()
{
    ::paperbox::host::WorkerConnection connection;
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
    const auto before = pollCalls.load();
    std::this_thread::sleep_for(std::chrono::milliseconds(500));
    std::printf("stopped_poll_calls_per_500ms=%u\n", pollCalls.load() - before);
}

} // namespace

extern "C" int __real_poll(pollfd*, nfds_t, int);

extern "C" int __wrap_poll(pollfd* descriptors, nfds_t count, int timeout)
{
    ++pollCalls;
    return __real_poll(descriptors, count, timeout);
}

namespace paperbox::host {

struct TransportTests {
    static void benchmarkNotifications()
    {
        ::paperbox::internal::protocol::PageLinksNotification batch;
        batch.generation = 1;
        for (int page = 0; page < 100; ++page) {
            ::paperbox::model::PageLinks links { page, { } };
            for (int index = 0; index < 100; ++index) {
                ::paperbox::model::Link link;
                link.right = link.bottom = 1;
                link.target.uri = std::string(256, 'a');
                links.links.push_back(std::move(link));
            }
            batch.pages.push_back(std::move(links));
        }
        WorkerSession session(
            [](Event event) { checksum += std::get<signal::PageLinksReadyEvent>(event).pages.size(); });
        session.m_linkGeneration = 1;
        std::vector<double> samples;
        for (int trial = 0; trial < 101; ++trial) {
            ::paperbox::internal::protocol::NotificationMessage notification { batch };
            const auto started = Clock::now();
            if (!session.handleNotification(std::move(notification)))
                throw std::runtime_error("benchmark notification rejected");
            samples.push_back(std::chrono::duration<double, std::micro>(Clock::now() - started).count());
        }
        std::printf("notification_us_per_10000_links=%.2f\n", median(std::move(samples)));
    }
};

} // namespace paperbox::host

int main()
{
    benchmarkEncoding();
    ::paperbox::host::TransportTests::benchmarkNotifications();
    benchmarkIdlePolling();
    std::printf("checksum=%llu\n", static_cast<unsigned long long>(checksum));
}
