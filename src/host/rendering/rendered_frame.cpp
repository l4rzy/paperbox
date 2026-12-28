// SPDX-FileCopyrightText: 2026 l4rzy <me@23ro.org>
// SPDX-License-Identifier: GPL-3.0-or-later

#include "host/rendering/frame_store.hpp"
#include "internal/protocol/types.hpp"

#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <mutex>
#include <sys/mman.h>
#include <sys/stat.h>
#include <utility>

#include "internal/protocol/limits.hpp"
#include "internal/transport/frame_buffer.hpp"
#include <paperbox/file_descriptor.hpp>

namespace paperbox {

RenderedFrame::RenderedFrame() noexcept = default;
RenderedFrame::~RenderedFrame() = default;
RenderedFrame::RenderedFrame(const RenderedFrame&) noexcept = default;
RenderedFrame& RenderedFrame::operator=(const RenderedFrame&) noexcept = default;
RenderedFrame::RenderedFrame(RenderedFrame&&) noexcept = default;
RenderedFrame& RenderedFrame::operator=(RenderedFrame&&) noexcept = default;

RenderedFrame::operator bool() const noexcept
{
    return bool(m_storage);
}

struct host::FrameStore::ReleaseQueue {
    std::mutex mutex;
    std::uint64_t session = 0;
    bool active = true;
    std::function<void()> wakeup;
    std::deque<host::FrameRelease> pending;

    void enqueue(std::uint64_t slot, std::uint64_t lease)
    {
        const std::lock_guard lock(mutex);
        if (!active)
            return;
        const bool wasEmpty = pending.empty();
        pending.push_back({ session, slot, lease });
        if (wasEmpty && wakeup)
            wakeup();
    }
};

struct RenderedFrame::Mapping {
    void* address = MAP_FAILED;
    std::size_t size = 0;

    ~Mapping()
    {
        if (address != MAP_FAILED)
            ::munmap(address, size);
    }

    // Borrows the descriptor; acquire() owns and closes it on every path.
    static std::shared_ptr<Mapping> mapDescriptor(int descriptor, std::string* error)
    {
        const auto fail = [&](const char* message) {
            if (error)
                *error = message;
            return std::shared_ptr<Mapping> { };
        };

        struct stat info { };
        if (::fstat(descriptor, &info) != 0)
            return fail(std::strerror(errno));
        if (!S_ISREG(info.st_mode) || info.st_size < 0)
            return fail("frame descriptor is not a regular file");
        const auto mappingSize =
            ::paperbox::internal::ipc::checkedFrameMappingSize(static_cast<std::uint64_t>(info.st_size));
        if (!mappingSize)
            return fail("frame descriptor size is outside the permitted range");

        constexpr int requiredSeals = F_SEAL_SHRINK | F_SEAL_GROW;
        const int seals = ::fcntl(descriptor, F_GET_SEALS);
        if (seals < 0 || (seals & requiredSeals) != requiredSeals)
            return fail("frame descriptor is not size-sealed");

        auto mapping = std::make_shared<Mapping>();
        mapping->size = *mappingSize;
        mapping->address = ::mmap(nullptr, *mappingSize, PROT_READ, MAP_SHARED, descriptor, 0);
        if (mapping->address == MAP_FAILED)
            return fail(std::strerror(errno));
        return mapping;
    }
};

struct RenderedFrame::Storage {
    std::shared_ptr<Mapping> mapping;
    ::paperbox::internal::protocol::RenderFrame frame;
    std::weak_ptr<host::FrameStore::ReleaseQueue> releases;

    ~Storage()
    {
        if (!frame.slotId || !frame.leaseId)
            return;
        if (const auto queue = releases.lock()) {
            try {
                queue->enqueue(frame.slotId, frame.leaseId);
            } catch (...) {
                // Destructors are noexcept; release failures must not terminate the process.
            }
        }
    }
};

int RenderedFrame::width() const noexcept
{
    return m_storage ? m_storage->frame.width : 0;
}

int RenderedFrame::height() const noexcept
{
    return m_storage ? m_storage->frame.height : 0;
}

int RenderedFrame::stride() const noexcept
{
    return m_storage ? m_storage->frame.stride : 0;
}

std::span<const std::byte> RenderedFrame::pixels() const noexcept
{
    if (!m_storage)
        return { };
    return { static_cast<const std::byte*>(::paperbox::internal::ipc::framePixelData(m_storage->mapping->address)),
             static_cast<std::size_t>(height()) * static_cast<std::size_t>(stride()) };
}

host::FrameStore::~FrameStore()
{
    close();
}

void host::FrameStore::start(std::uint64_t session, std::function<void()> wakeup)
{
    close();
    m_releases = std::make_shared<ReleaseQueue>();
    m_releases->session = session;
    m_releases->wakeup = std::move(wakeup);
}

void host::FrameStore::close()
{
    if (m_releases) {
        {
            const std::lock_guard lock(m_releases->mutex);
            m_releases->active = false;
            m_releases->wakeup = { };
            m_releases->pending.clear();
        }
        m_releases.reset();
    }
    clearMappings();
}

void host::FrameStore::clearMappings()
{
    m_slots.clear();
}

std::deque<host::FrameRelease> host::FrameStore::takeReleases()
{
    std::deque<host::FrameRelease> result;
    if (m_releases) {
        const std::lock_guard lock(m_releases->mutex);
        result.swap(m_releases->pending);
    }
    return result;
}

RenderedFrame host::FrameStore::acquire(const ::paperbox::internal::protocol::RenderFrame& frame,
                                        std::uint64_t requestId,
                                        int descriptor,
                                        std::string* error)
{
    ::paperbox::FileDescriptor owned(descriptor);

    const auto fail = [&](const char* message) {
        if (error)
            *error = message;
        return RenderedFrame { };
    };
    if (!m_releases)
        return fail("frame store is closed");

    // Own the lease before validation so rejected pooled frames release it too.
    auto storage = std::make_shared<RenderedFrame::Storage>();
    storage->frame = frame;
    storage->releases = m_releases;
    if (frame.slotId && !frame.leaseId)
        return fail("pooled frame has no lease");

    const auto slot = m_slots.find(frame.slotId);
    const bool reuseSlot = frame.slotId && slot != m_slots.end();
    if (reuseSlot) {
        if (frame.transferId || descriptor >= 0)
            return fail("known frame slot has an unexpected descriptor");
        storage->mapping = slot->second;
    } else {
        if (!frame.transferId || descriptor < 0)
            return fail("new frame has no descriptor");
        if (frame.slotId && m_slots.size() >= ::paperbox::internal::protocol::limit::MaxFrameSlotCount)
            return fail("too many mapped frame slots");
        storage->mapping = RenderedFrame::Mapping::mapDescriptor(descriptor, error);
        if (!storage->mapping)
            return { };
    }

    const auto& mapping = *storage->mapping;
    const auto* header = static_cast<const ::paperbox::internal::ipc::FrameBufferHeader*>(mapping.address);
    if (!::paperbox::internal::ipc::validateRenderFrame(header, frame, requestId, mapping.size))
        return fail("invalid render frame header or geometry");
    if (frame.slotId && !reuseSlot)
        m_slots.emplace(frame.slotId, storage->mapping);
    RenderedFrame result;
    result.m_storage = std::move(storage);
    return result;
}

} // namespace paperbox
