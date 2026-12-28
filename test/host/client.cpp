// SPDX-FileCopyrightText: 2026 l4rzy <me@23ro.org>
// SPDX-License-Identifier: GPL-3.0-or-later
#include "host/runtime/restart_policy.hpp"
#include "host/transport/worker_connection.hpp"
#include <csignal>
#include <cstdio>
#include <paperbox/client.hpp>
#include <stdexcept>
#include <thread>
#include <unistd.h>
#define CHECK(condition)                                                                                               \
    do {                                                                                                               \
        if (!(condition)) {                                                                                            \
            std::fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #condition);                                       \
            throw std::runtime_error("check failed");                                                                  \
        }                                                                                                              \
    } while (false)
using namespace paperbox;
using namespace std::chrono_literals;

template <class T> T waitFor(::paperbox::host::WorkerConnection& client)
{
    const auto until = std::chrono::steady_clock::now() + 5s;
    while (std::chrono::steady_clock::now() < until) {
        if (auto event = client.waitEvent(100ms)) {
            if (auto* value = std::get_if<T>(&*event))
                return *value;
            CHECK(!std::holds_alternative<::paperbox::signal::WorkerUnavailableEvent>(*event));
        }
    }
    throw std::runtime_error("event deadline exceeded");
}

void restartPolicy()
{
    using Clock = ::paperbox::host::RestartPolicy::Clock;
    const Clock::time_point now { };

    struct Case {
        int recorded;
        std::chrono::milliseconds elapsed;
        int expected;
    };

    for (const auto& row :
         { Case { 0, 0ms, 250 }, Case { 1, 0ms, 250 }, Case { 2, 4999ms, -1 }, Case { 2, 5000ms, 250 } }) {
        ::paperbox::host::RestartPolicy policy;
        for (int i = 0; i < row.recorded; ++i)
            policy.recordRestart(now);
        const auto delay = policy.nextDelay(now + row.elapsed);
        CHECK((delay ? delay->count() : -1) == row.expected);
    }
    ::paperbox::host::RestartPolicy policy;
    for (const auto expected : { 250ms, 500ms, 1000ms })
        CHECK(policy.nextDelay(now) == expected);
    CHECK(!policy.nextDelay(now));
    CHECK(!policy.nextDelay(now + 10s));
    policy.reset();
    CHECK(policy.nextDelay(now) == 250ms);
    policy.disable();
    CHECK(!policy.nextDelay(now));
    policy.reset();
    policy.nextDelay(now);
    policy.recordRestart(now);
    CHECK(policy.nextDelay(now) == 250ms);
}

void initialAndCancelledJobs()
{
    ::paperbox::RenderedFrame retained;
    std::optional<::paperbox::RenderJob> pending;
    {
        ::paperbox::WorkerClient client;
        CHECK(client.state() == ::paperbox::State::Stopped);
        client.commitSessionReady();
        CHECK(client.state() == ::paperbox::State::Ready);
        client.commitSessionFailed();
        CHECK(client.state() == ::paperbox::State::Failed);
        client.commitSessionReady();
        CHECK(client.state() == ::paperbox::State::Ready);
        auto empty = client.renderAsync({ .width = 160, .height = 160 });
        CHECK(empty.waitFor(0ms));
        CHECK(!empty.takeResult());
        client.stop();
        CHECK(client.state() == ::paperbox::State::Stopped);
        CHECK(client.startSession({ WORKER_BUILD_PATH, { }, { } }));
        CHECK(client.open(TEST_PDF_PATH));
        auto abandoned = client.renderAsync({ .width = 800, .height = 800 });
        abandoned.cancel();
        CHECK(abandoned.waitFor(0ms));
        const auto cancelled = abandoned.takeResult();
        CHECK(!cancelled && cancelled.error().code == model::ErrorCode::Cancelled);
        auto result = client.renderAsync({ .width = 160, .height = 160 }).takeResult();
        CHECK(result && result->frame);
        retained = std::move(result->frame);
        auto metadata = std::async(std::launch::async, [&] { return client.getDocumentInfo().pageCount; });
        auto text = std::async(std::launch::async, [&] { return client.extractPageText(0, 72, 72); });
        CHECK(metadata.get() > 0 && text.get());
        pending.emplace(client.renderAsync({ .width = 800, .height = 800 }));
        client.stop();
    }
    CHECK(pending->waitFor(1s));
    (void)pending->takeResult();
    pending->cancel();
    CHECK(!retained.pixels().empty());
}

void setupResults()
{
    using enum model::ErrorCode;
    WorkerClient client;

    struct StartCase {
        const char* executable;
        model::ErrorCode code;
    };

    for (const auto& row : { StartCase { TEST_PDF_PATH, InvalidRequest }, StartCase { "/bin/false", Unavailable } }) {
        const auto start = client.startSession({ .binary = row.executable });
        CHECK(!start && start.error().code == row.code && !start.error().message.empty());
        CHECK(client.state() == State::Stopped && !client.isConnected());
    }

    CHECK(client.startSession({ .binary = WORKER_BUILD_PATH }));
    CHECK(client.state() == State::Ready && client.isConnected());
    model::DocumentSettings invalid;
    invalid.graphicsAntialiasing = -1;
    const auto settings = client.applySettings(invalid);
    CHECK(!settings && settings.error().code == InvalidRequest && !settings.error().message.empty());
    CHECK(client.applySettings({ }));
    client.stop();
    const auto stopped = client.applySettings({ });
    CHECK(!stopped && stopped.error().code == Unavailable);
}

void buildsRejectionOnlyWhenNeeded()
{
    ::paperbox::host::WorkerConnection connection;
    int rejections = 0;
    const auto run = [](auto&) {
        return true;
    };
    const auto reject = [&] {
        ++rejections;
        return false;
    };

    struct Case {
        bool connected;
        int rejections;
    };

    for (const auto& row : { Case { false, 2 }, Case { true, 2 }, Case { false, 4 } }) {
        if (row.connected)
            CHECK(connection.start({ WORKER_BUILD_PATH, { }, { } }));
        else
            connection.stop();
        CHECK(connection.invoke(run, reject) == row.connected);
        CHECK(connection.enqueue(run, reject, { }).get() == row.connected);
        CHECK(rejections == row.rejections);
    }
}

void recoveryAndExhaustion()
{
    ::paperbox::host::WorkerConnection client(true);
    CHECK(client.start({ WORKER_BUILD_PATH, { }, { } }));
    CHECK(client.invoke([](auto& session) { return session.open(TEST_PDF_PATH, { }).has_value(); }));
    const auto epoch = client.documentEpoch();
    for (std::uint64_t cycle = 1; cycle <= 3; ++cycle) {
        CHECK(::kill(static_cast<pid_t>(client.workerInfo().pid), SIGKILL) == 0);
        waitFor<::paperbox::signal::WorkerDiedEvent>(client);
        if (cycle == 3) {
            waitFor<::paperbox::signal::WorkerUnavailableEvent>(client);
            CHECK(client.state() == ::paperbox::State::Failed);
            break;
        }
        waitFor<::paperbox::signal::WorkerRestartedEvent>(client);
        CHECK(client.state() == ::paperbox::State::Recovering);
        CHECK(client.invoke([](auto& session) { return session.isConnected(); }) && client.restartCount() == cycle);
        CHECK(client.documentEpoch() > epoch);
        CHECK(client.invoke([](auto& session) { return session.getDocumentInfo({ }).pageCount; })
              == 0); // recovery does not reopen the source
        CHECK(client.invoke([](auto& session) { return session.open(TEST_PDF_PATH, { }).has_value(); }));
        CHECK(client.state() == ::paperbox::State::Recovering);
        client.commitSessionReady();
        CHECK(client.state() == ::paperbox::State::Ready);
    }
    CHECK(client.restartCount() == 2);
    CHECK(client.start({ WORKER_BUILD_PATH, { }, { } }));
    CHECK(client.state() == ::paperbox::State::Ready && client.restartCount() == 2);
    CHECK(client.takeEvents().empty());
    CHECK(::kill(static_cast<pid_t>(client.workerInfo().pid), SIGKILL) == 0);
    waitFor<::paperbox::signal::WorkerDiedEvent>(client);
    client.stop();
    std::this_thread::sleep_for(350ms);
    CHECK(client.state() == ::paperbox::State::Stopped && client.restartCount() == 2);
    CHECK(client.workerInfo().pid == 0 && client.takeEvents().empty());
}

void sourceReaderSurvivesClose()
{
    ::paperbox::host::WorkerConnection client(true);
    const auto openSource = [&] {
        return client.invoke([](auto& session) { return session.openSourceInput(); });
    };
    CHECK(!openSource());
    CHECK(client.start({ WORKER_BUILD_PATH, { }, { } }));
    CHECK(client.invoke([](auto& session) { return session.open(TEST_PDF_PATH, { }).has_value(); }));
    auto first = openSource();
    auto second = openSource();
    CHECK(first && second);
    CHECK(client.invoke([](auto& session) { return session.close(); }));
    CHECK(!openSource());
    for (int fd : { first.get(), second.get() }) {
        char header[5];
        CHECK(::read(fd, header, sizeof(header)) == sizeof(header));
        CHECK(std::string_view(header, sizeof(header)) == "%PDF-");
    }
}

void failedRetries()
{
    char pattern[] = "/tmp/paperbox-retries-XXXXXX";
    const char* root = ::mkdtemp(pattern);
    CHECK(root);

    struct Cleanup {
        std::filesystem::path path;

        ~Cleanup() { std::filesystem::remove_all(path); }
    } cleanup { root };

    const auto binary = cleanup.path / "worker";
    std::filesystem::create_symlink(WORKER_BUILD_PATH, binary);
    ::paperbox::host::WorkerConnection client(true);
    CHECK(client.start({ binary, { }, { } }));
    const auto pid = client.workerInfo().pid;
    std::filesystem::remove(binary);
    std::filesystem::create_symlink("/bin/false", binary);
    CHECK(::kill(static_cast<pid_t>(pid), SIGKILL) == 0);
    waitFor<::paperbox::signal::WorkerDiedEvent>(client);
    waitFor<::paperbox::signal::WorkerUnavailableEvent>(client);
    CHECK(client.state() == ::paperbox::State::Failed && client.restartCount() == 0);
    CHECK(client.workerInfo().pid == 0 && !client.invoke([](auto& session) { return session.isConnected(); }));
}

void exportResultSurvivesStop()
{
    char pattern[] = "/tmp/paperbox-export-stop-XXXXXX";
    const char* root = ::mkdtemp(pattern);
    CHECK(root);

    struct Cleanup {
        std::filesystem::path path;

        ~Cleanup() { std::filesystem::remove_all(path); }
    } cleanup { root };

    ::paperbox::WorkerClient client;
    CHECK(client.startSession({ WORKER_BUILD_PATH, { }, { } }));
    CHECK(client.open(std::filesystem::path(TEST_PDF_PATH).parent_path().parent_path() / "epub/sample.epub",
                      { .type = model::DocumentType::Epub }));
    const auto target = cleanup.path / "export.pdf";
    const auto job = client.submitExport(target, { "pdf", model::ExportProfileId::SourceWithReferences, { }, 0 });
    CHECK(job);
    client.stop();
    const auto events = client.takeEvents();
    int completions = 0;
    for (const auto& event : events) {
        if (const auto* result = std::get_if<::paperbox::signal::ExportProgressEvent>(&event)) {
            CHECK(result->jobId == *job);
            CHECK(result->done());
            CHECK(std::filesystem::exists(target) == (result->phase == ::paperbox::model::ExportPhase::Succeeded));
            ++completions;
        }
    }
    CHECK(completions == 1);
}

void wakeupAndStop()
{
    ::paperbox::host::WorkerConnection client(true);
    CHECK(client.start({ WORKER_BUILD_PATH, { }, { } }));
    std::atomic<int> wakes = 0;
    client.setEventWakeup([&] { ++wakes; });
    auto waiter = std::async(std::launch::async, [&] { return client.waitEvent(5s); });
    client.stop();
    CHECK(waiter.wait_for(1s) == std::future_status::ready);
    CHECK(!waiter.get());
    client.setEventWakeup({ });
    const auto count = wakes.load();
    CHECK(client.start({ WORKER_BUILD_PATH, { }, { } }));
    CHECK(::kill(static_cast<pid_t>(client.workerInfo().pid), SIGKILL) == 0);
    waitFor<::paperbox::signal::WorkerDiedEvent>(client);
    CHECK(wakes.load() == count);
    client.stop();
}

int main()
{
    try {
        restartPolicy();
        initialAndCancelledJobs();
        setupResults();
        buildsRejectionOnlyWhenNeeded();
        recoveryAndExhaustion();
        failedRetries();
        sourceReaderSurvivesClose();
        wakeupAndStop();
        exportResultSurvivesStop();
    } catch (const std::exception& error) {
        std::fprintf(stderr, "%s\n", error.what());
        return 1;
    }
    return 0;
}
