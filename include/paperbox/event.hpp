// SPDX-FileCopyrightText: 2026 l4rzy <me@23ro.org>
// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef PAPERBOX_EVENT_HPP
#define PAPERBOX_EVENT_HPP
#include <cstdint>
#include <paperbox/model/export.hpp>
#include <paperbox/model/types.hpp>
#include <string>
#include <variant>
#include <vector>

/// Asynchronous event payloads delivered by WorkerClient::takeEvents().
namespace paperbox::signal {

/// Diagnostic for an operation failure reported through the event queue.
struct OperationFailedEvent {
    /// Human-readable failure detail for logging or display.
    std::string message;
    /// Stable error category for program decisions.
    ::paperbox::model::ErrorCode code;
};

/// The session lost its worker. An exit code of -1 means no process status was available.
struct WorkerDiedEvent {
    /// Process exit status, or -1 when no status was available.
    int exitCode;
};

/// A replacement worker connected. Reopen the document before marking the session ready.
struct WorkerRestartedEvent { };

/// The client reached a terminal failure and requires an explicit start.
struct WorkerUnavailableEvent { };

/// An asynchronous OCR job finished. Use its ID to retrieve the status and text.
struct OcrDoneEvent {
    /// Job ID accepted by WorkerClient::submitOcrPage().
    std::uint64_t jobId;
    /// Zero-based page index in the source document.
    std::int32_t page;
};

/// Links extracted asynchronously after opening a document.
struct PageLinksReadyEvent {
    /// Apply these results only while this matches WorkerClient::documentEpoch().
    std::uint64_t epoch;
    /// Links grouped by page, valid only for matching epoch.
    std::vector<::paperbox::model::PageLinks> pages;
    /// A resource limit prevented collecting the full set of links.
    bool resourceLimited;
    /// Diagnostic detail when link extraction encountered an error.
    std::string error;
};

/// Ebook export lifecycle. Page counts apply to CreatingPages and Finalizing.
/// Worker success means the descriptor holds a complete PDF; host success is
/// emitted only after publishing the destination file.
struct ExportProgressEvent {
    /// Job ID returned by WorkerClient::submitExport().
    std::uint64_t jobId = 0;
    /// Units completed in the current phase.
    std::int32_t completed = 0;
    /// Total units in the current phase, or zero when unknown.
    std::int32_t total = 0;
    /// Current lifecycle phase of the export.
    model::ExportPhase phase = model::ExportPhase::CreatingPages;
    /// Diagnostic detail when the export failed.
    std::string error;

    /// True when the export has succeeded or failed and no further progress is expected.
    [[nodiscard]] bool done() const
    {
        return phase == model::ExportPhase::Succeeded || phase == model::ExportPhase::Failed;
    }
};

} // namespace paperbox::signal

namespace paperbox {

/// Value delivered by WorkerClient::takeEvents().
using Event = std::variant<signal::OperationFailedEvent,
                           signal::WorkerDiedEvent,
                           signal::WorkerRestartedEvent,
                           signal::WorkerUnavailableEvent,
                           signal::OcrDoneEvent,
                           signal::PageLinksReadyEvent,
                           signal::ExportProgressEvent>;

} // namespace paperbox
#endif
