// SPDX-FileCopyrightText: 2026 l4rzy <me@23ro.org>
// SPDX-License-Identifier: GPL-3.0-or-later

#include "host/rendering/frame_store.hpp"
#include "internal/protocol/limits.hpp"
#include "support/frame_fixture.hpp"

#include <atomic>
#include <cerrno>
#include <cstdio>
#include <latch>
#include <stdexcept>
#include <thread>
#include <vector>

#define CHECK(condition)                                                                                               \
    do {                                                                                                               \
        if (!(condition)) {                                                                                            \
            std::fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #condition);                                       \
            return false;                                                                                              \
        }                                                                                                              \
    } while (false)

namespace {

using namespace paperbox;

bool copiesReleaseOnFinalDestruction()
{
    ::paperbox::RenderedFrame empty;
    CHECK(!empty && empty.width() == 0 && empty.height() == 0 && empty.stride() == 0);
    CHECK(empty.pixels().empty());
    test::FrameFixture fixture;
    CHECK(fixture.create());
    ::paperbox::host::FrameStore store;
    std::atomic<int> wakes = 0;
    store.start(7, [&] { ++wakes; });
    const int descriptor = fixture.duplicate();
    auto frame = store.acquire(fixture.frame, 42, descriptor);
    CHECK(frame && ::fcntl(descriptor, F_GETFD) == -1 && errno == EBADF);
    CHECK(frame.width() == 2 && frame.height() == 2 && frame.stride() == 12);
    CHECK(frame.pixels().size() == 24);
    CHECK(frame.pixels().front() == std::byte { 0x42 });
    const auto* originalPixels = frame.pixels().data();
    auto copy = frame;
    CHECK(copy.pixels().data() == frame.pixels().data());
    frame = { };
    CHECK(store.takeReleases().empty() && wakes == 0);
    std::jthread destroy([retained = std::move(copy)]() mutable { retained = { }; });
    destroy.join();
    const auto releases = store.takeReleases();
    CHECK(wakes == 1 && releases.size() == 1);
    CHECK(releases.front().session == 7 && releases.front().slotId == 1 && releases.front().leaseId == 1);
    CHECK(store.takeReleases().empty());
    // Known slots reuse the same mapping without another descriptor.
    fixture.frame.transferId = 0;
    fixture.frame.leaseId = 2;
    fixture.header.requestId = 43;
    CHECK(::pwrite(fixture.fd, &fixture.header, sizeof(fixture.header), 0)
          == static_cast<ssize_t>(sizeof(fixture.header)));
    auto reused = store.acquire(fixture.frame, 43, -1);
    CHECK(reused && reused.pixels().front() == std::byte { 0x42 });
    CHECK(reused.pixels().data() == originalPixels);
    reused = { };
    CHECK(store.takeReleases().front().leaseId == 2 && wakes == 2);
    return true;
}

bool mappingsOutliveSessions()
{
    for (const bool pooled : { false, true }) {
        for (const bool restart : { false, true }) {
            test::FrameFixture fixture;
            if (!pooled)
                fixture.frame.slotId = fixture.frame.leaseId = 0;
            CHECK(fixture.create());
            auto store = std::make_unique<::paperbox::host::FrameStore>();
            int oldWakes = 0, newWakes = 0;
            store->start(1, [&] { ++oldWakes; });
            auto oldFrame = store->acquire(fixture.frame, 42, fixture.duplicate());
            CHECK(oldFrame);
            store->clearMappings();
            CHECK(oldFrame.pixels().front() == std::byte { 0x42 });
            store->close();
            CHECK(oldFrame.pixels().back() == std::byte { 0x42 });
            ::paperbox::RenderedFrame newFrame;
            if (restart) {
                store->start(2, [&] { ++newWakes; });
                newFrame = store->acquire(fixture.frame, 42, fixture.duplicate());
                CHECK(newFrame);
                oldFrame = { };
                CHECK(oldWakes == 0 && newWakes == 0 && store->takeReleases().empty());
            }
            store.reset();
            CHECK((restart ? newFrame : oldFrame).pixels().front() == std::byte { 0x42 });
            std::jthread destroy([first = std::move(oldFrame), second = std::move(newFrame)]() mutable {
                first = { };
                second = { };
            });
            destroy.join();
            CHECK(oldWakes == 0 && newWakes == 0);
        }
    }
    return true;
}

bool invalidFramesAreRejected()
{
    enum class Fault {
        Magic,
        Version,
        Request,
        HeaderWidth,
        Format,
        Stride,
        Width,
        Height,
        TruncatedPixels,
        ShortHeader,
        Oversize,
        Unsealed,
        MissingLease,
        MissingTransfer,
        NonRegular,
        MissingDescriptor
    };
    for (const auto fault : { Fault::Magic,
                              Fault::Version,
                              Fault::Request,
                              Fault::HeaderWidth,
                              Fault::Format,
                              Fault::Stride,
                              Fault::Width,
                              Fault::Height,
                              Fault::TruncatedPixels,
                              Fault::ShortHeader,
                              Fault::Oversize,
                              Fault::Unsealed,
                              Fault::MissingLease,
                              Fault::MissingTransfer,
                              Fault::NonRegular,
                              Fault::MissingDescriptor }) {
        test::FrameFixture fixture;
        std::size_t size = sizeof(::paperbox::internal::ipc::FrameBufferHeader) + 24;
        int seals = F_SEAL_SHRINK | F_SEAL_GROW;
        switch (fault) {
        case Fault::Magic:
            fixture.header.magic = 0;
            break;
        case Fault::Version:
            ++fixture.header.version;
            break;
        case Fault::Request:
            ++fixture.header.requestId;
            break;
        case Fault::HeaderWidth:
            ++fixture.header.width;
            break;
        case Fault::Format:
            fixture.frame.format = fixture.header.format = 99;
            break;
        case Fault::Stride:
            fixture.frame.stride = fixture.header.stride = 1;
            break;
        case Fault::Width:
            fixture.frame.width = 0;
            break;
        case Fault::Height:
            fixture.frame.height = -1;
            break;
        case Fault::TruncatedPixels:
            --size;
            break;
        case Fault::ShortHeader:
            size = sizeof(::paperbox::internal::ipc::FrameBufferHeader) - 1;
            break;
        case Fault::Oversize:
            size = ::paperbox::limit::MaxSharedFrameBytes + 1;
            break;
        case Fault::Unsealed:
            seals = 0;
            break;
        case Fault::MissingLease:
            fixture.frame.leaseId = 0;
            break;
        case Fault::MissingTransfer:
            fixture.frame.transferId = 0;
            break;
        case Fault::NonRegular:
        case Fault::MissingDescriptor:
            break;
        }
        CHECK(fixture.create(size, seals));
        ::paperbox::host::FrameStore store;
        store.start(4, { });
        std::string error;
        int descriptor = fixture.duplicate();
        if (fault == Fault::NonRegular || fault == Fault::MissingDescriptor) {
            ::close(descriptor);
            descriptor = -1;
            if (fault == Fault::NonRegular) {
                int pipe[2];
                CHECK(::pipe(pipe) == 0);
                descriptor = pipe[0];
                ::close(pipe[1]);
            }
        }
        CHECK(!store.acquire(fixture.frame, 42, descriptor, &error));
        CHECK(!error.empty() && ::fcntl(descriptor, F_GETFD) == -1 && errno == EBADF);
        const auto releases = store.takeReleases();
        CHECK(releases.size() == (fault == Fault::MissingLease ? 0u : 1u));
        if (!releases.empty())
            CHECK(releases.front().session == 4 && releases.front().slotId == 1 && releases.front().leaseId == 1);
    }
    return true;
}

bool slotLimitsPreserveTransientFrames()
{
    test::FrameFixture fixture;
    CHECK(fixture.create());
    ::paperbox::host::FrameStore store;
    store.start(1, { });
    std::vector<::paperbox::RenderedFrame> retained;
    for (std::uint64_t slot = 1; slot <= ::paperbox::internal::protocol::limit::MaxFrameSlotCount; ++slot) {
        fixture.frame.slotId = slot;
        auto frame = store.acquire(fixture.frame, 42, fixture.duplicate());
        CHECK(frame);
        retained.push_back(std::move(frame));
    }
    ++fixture.frame.slotId;
    CHECK(!store.acquire(fixture.frame, 42, fixture.duplicate()));
    CHECK(store.takeReleases().size() == 1);
    fixture.frame.slotId = fixture.frame.leaseId = 0;
    auto transient = store.acquire(fixture.frame, 42, fixture.duplicate());
    CHECK(transient);
    const auto address = reinterpret_cast<std::uintptr_t>(transient.pixels().data());
    const auto page = address - address % static_cast<std::uintptr_t>(::sysconf(_SC_PAGESIZE));
    transient = { };
    unsigned char residency = 0;
    CHECK(::mincore(reinterpret_cast<void*>(page), 1, &residency) == -1 && errno == ENOMEM);
    CHECK(store.takeReleases().empty());
    retained.clear();
    CHECK(store.takeReleases().size() == ::paperbox::internal::protocol::limit::MaxFrameSlotCount);
    return true;
}

bool closeSynchronizesWithReleases()
{
    test::FrameFixture fixture;
    CHECK(fixture.create());
    for (int attempt = 0; attempt < 64; ++attempt) {
        ::paperbox::host::FrameStore store;
        std::atomic<bool> closed = false;
        std::atomic<int> lateCallbacks = 0;
        store.start(1, [&] {
            if (closed)
                ++lateCallbacks;
        });
        auto frame = store.acquire(fixture.frame, 42, fixture.duplicate());
        CHECK(frame);
        std::latch ready(1);
        std::jthread destroy([retained = std::move(frame), &ready]() mutable {
            ready.wait();
            retained = { };
        });
        ready.count_down();
        store.close();
        closed = true;
        destroy.join();
        CHECK(lateCallbacks == 0 && store.takeReleases().empty());
    }
    return true;
}

bool throwingWakeupDoesNotEscapeDestruction()
{
    test::FrameFixture fixture;
    CHECK(fixture.create());
    ::paperbox::host::FrameStore store;
    store.start(1, [] { throw std::runtime_error("wakeup failed"); });
    auto frame = store.acquire(fixture.frame, 42, fixture.duplicate());
    CHECK(frame);
    frame = { };
    const auto releases = store.takeReleases();
    CHECK(releases.size() == 1);
    CHECK(releases.front().session == 1 && releases.front().slotId == 1 && releases.front().leaseId == 1);
    return true;
}

} // namespace

int main()
{
    return copiesReleaseOnFinalDestruction() && mappingsOutliveSessions() && invalidFramesAreRejected()
            && slotLimitsPreserveTransientFrames() && closeSynchronizesWithReleases()
            && throwingWakeupDoesNotEscapeDestruction()
        ? 0
        : 1;
}
