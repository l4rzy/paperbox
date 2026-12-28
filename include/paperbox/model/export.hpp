// SPDX-FileCopyrightText: 2026 l4rzy <me@23ro.org>
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef PAPERBOX_MODEL_EXPORT_HPP
#define PAPERBOX_MODEL_EXPORT_HPP
#include <cstdint>
#include <string>
#include <vector>

namespace paperbox::model {

/// How a profile represents page content in the output.
enum class ExportRepresentation : std::uint8_t { Native, Vector, Raster, Text, OriginalSource };
/// Whether the writer uses the active document or reopens the retained source.
enum class ExportContent : std::uint8_t { LiveDocument, OriginalSource };
/// Cancellation behavior advertised by the profile.
enum class ExportCancellation : std::uint8_t { QueuedOnly, ActiveCooperative, DrainAndDiscard };
/// Bit flags describing requested export features.
enum class ExportFlag : std::uint32_t {
    PageSelection = 1,
    IncludeAnnotations = 2,
    FlattenAnnotations = 4,
    IncludeReferences = 8
};

/// Select a profile by ID within the chosen output format.
enum class ExportProfileId : std::uint8_t {
    Invalid = 0,
    Native = 1,
    Print = 2,
    Flattened = 3,
    WithReferences = 4,
    SourceWithReferences = 5,
    Converted = 6
};

/// Capabilities and content semantics of one writer profile.
struct ExportProfile {
    /// Profile selected by ExportOptions::profileId.
    ExportProfileId id = ExportProfileId::Invalid;
    /// Representation of page content in the output.
    ExportRepresentation representation = ExportRepresentation::Native;
    /// Whether the writer uses the live document or the retained source.
    ExportContent content = ExportContent::LiveDocument;
    /// Bit mask of ExportFlag values supported by this profile.
    std::uint32_t supportedFlags = 0;
    /// Whether the profile writes pending document edits.
    bool includesUnsavedChanges = false;
    /// Whether the profile can run through the synchronous export API.
    bool synchronous = true;
    /// Whether the profile can run through the background export API.
    bool asynchronous = false;
    /// Cancellation behavior when the profile runs asynchronously.
    ExportCancellation cancellation = ExportCancellation::QueuedOnly;
};

/// Output format advertised for the current document. Use id as ExportOptions::formatId.
struct OutputFormatInfo {
    /// Format identifier accepted by ExportOptions::formatId.
    std::string id;
    /// MIME type of the produced output.
    std::string mimeType;
    /// Preferred filename extensions for the output format.
    std::vector<std::string> extensions;
    /// Writer profiles advertised for the format.
    std::vector<ExportProfile> profiles;
};

/// Format, profile, page selection, and required flags for an export.
struct ExportOptions {
    /// Output format identifier from OutputFormatInfo::id.
    std::string formatId;
    /// Writer profile identifier from OutputFormatInfo::profiles.
    ExportProfileId profileId = ExportProfileId::Invalid;
    /// Ordered zero-based page indices; empty selects all pages.
    std::vector<std::int32_t> pages;
    /// Required ExportFlag bits; unsupported requirements are rejected.
    std::uint32_t flags = 0;
};

/// Lifecycle phase reported for an export.
enum class ExportPhase : std::uint8_t { CreatingPages, Finalizing, Succeeded, Failed };

/// Returns a profile for the exact format, options, and execution mode, or nullptr.
/// The pointer borrows storage from formats. An empty page selection means all pages.
const ExportProfile* findExportProfile(const std::vector<OutputFormatInfo>& formats,
                                       const ExportOptions& options,
                                       bool asynchronous,
                                       std::int32_t pageCount,
                                       std::string* error = nullptr);

} // namespace paperbox::model
#endif
