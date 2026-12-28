// SPDX-FileCopyrightText: 2026 l4rzy <me@23ro.org>
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef PAPERBOX_WORKER_ENGINE_EXPORT_JOBS_HPP
#define PAPERBOX_WORKER_ENGINE_EXPORT_JOBS_HPP

#include <cstdint>
#include <memory>
#include <mutex>
#include <optional>
#include <vector>

#include "engine/export/progress.hpp"
#include "sys/sys.hpp"
#include <paperbox/event.hpp>
#include <paperbox/model/types.hpp>

namespace paperbox::worker::engine {

class DocumentBase;

/**
 * Background original-source export job runner.
 *
 * Runs one export at a time in a detached thread that owns a private
 * document opened from a transferred copy of the source file, so the
 * session document and the main event loop are never blocked or shared.
 * Page counts are sampled every two seconds from a latest-only mailbox.
 * Finalization and completion wake the eventfd-backed notification path.
 */
class ExportJobs {
public:
    ExportJobs();
    ~ExportJobs() = default;

    ExportJobs(const ExportJobs&) = delete;
    ExportJobs& operator=(const ExportJobs&) = delete;
    ExportJobs(ExportJobs&&) noexcept = delete;
    ExportJobs& operator=(ExportJobs&&) noexcept = delete;

    /// Test seam: constructs the job runner around a caller-provided eventfd
    /// descriptor, which may be invalid to exercise the disabled state.
    using DocumentFactory = std::unique_ptr<DocumentBase> (*)(::paperbox::model::DocumentType, std::size_t);
    explicit ExportJobs(::paperbox::worker::sys::FileDescriptor event);
    ExportJobs(::paperbox::worker::sys::FileDescriptor event, DocumentFactory factory);

    /// Returns the Linux eventfd descriptor notified on finalization and completion.
    [[nodiscard]] int eventFd() const noexcept;

    /// Submits a background export job. Consumes both descriptors on every
    /// path: rejection closes them here; a started job transfers ownership to
    /// the engine (DocumentBase::openFd/exportFd close them on
    /// all paths). Returns nullopt for unsupported types or until the previous
    /// export's completion has been drained.
    [[nodiscard]] std::optional<std::uint64_t>
    submit(int inputFd,
           int outputFd,
           const ::paperbox::model::DocumentSettings& settings,
           ::paperbox::model::ExportOptions options,
           ::paperbox::model::DocumentType type = ::paperbox::model::DocumentType::Epub);

    /// Samples progress and drains completion atomically, in lifecycle order.
    [[nodiscard]] std::vector<::paperbox::signal::ExportProgressEvent> drainNotifications();

    [[nodiscard]] bool active() const;

private:
    struct SharedState {
        std::mutex mutex;
        std::optional<::paperbox::signal::ExportProgressEvent> completion;
        ::paperbox::worker::sys::FileDescriptor event;
        std::uint64_t nextId = 1;
        bool active = false;
        std::optional<ExportProgress> progress;
    };

    DocumentFactory m_factory;
    std::shared_ptr<SharedState> m_state = std::make_shared<SharedState>();
};

} // namespace paperbox::worker::engine

#endif // PAPERBOX_WORKER_ENGINE_EXPORT_JOBS_HPP
