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
    ExportProfileId id = ExportProfileId::Invalid;
    ExportRepresentation representation = ExportRepresentation::Native;
    ExportContent content = ExportContent::LiveDocument;
    std::uint32_t supportedFlags = 0;
    bool includesUnsavedChanges = false;
    bool synchronous = true, asynchronous = false;
    ExportCancellation cancellation = ExportCancellation::QueuedOnly;
};

/// Output format advertised for the current document. Use id as ExportOptions::formatId.
struct OutputFormatInfo {
    std::string id, mimeType;
    std::vector<std::string> extensions;
    std::vector<ExportProfile> profiles;
};

struct ExportOptions {
    std::string formatId;
    ExportProfileId profileId = ExportProfileId::Invalid;
    std::vector<std::int32_t> pages; // Empty selects all; otherwise ordered zero-based indices.
    std::uint32_t flags = 0;         // Requirements; never silently ignored or approximated.
};

enum class ExportPhase : std::uint8_t { CreatingPages, Finalizing, Succeeded, Failed };

/// Returns a profile for the exact format, options, and execution mode, or nullptr.
/// The pointer borrows storage from formats. An empty page selection means all pages.
const ExportProfile* findExportProfile(const std::vector<OutputFormatInfo>& formats, const ExportOptions& options,
                                       bool asynchronous, std::int32_t pageCount, std::string* error = nullptr);

} // namespace paperbox::model
#endif
