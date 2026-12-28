// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef PAPERBOX_WORKER_ENGINE_EXPORT_FORMATS_HPP
#define PAPERBOX_WORKER_ENGINE_EXPORT_FORMATS_HPP
#include <paperbox/model/export.hpp>
#include <paperbox/model/types.hpp>

namespace paperbox::worker::engine {

using ::paperbox::model::DocumentType;
using ::paperbox::model::OutputFormatInfo;

// Inventory of the writers compiled into the current engine factory, not inferred
// from a suffix/MIME hint. Unknown backends advertise nothing. Revalidated on export.
inline std::vector<OutputFormatInfo> outputFormatsFor(DocumentType type)
{
    using R = ::paperbox::model::ExportRepresentation;
    using C = ::paperbox::model::ExportContent;
    using ::paperbox::model::ExportCancellation;
    using ::paperbox::model::ExportProfileId;
    constexpr auto pages = static_cast<std::uint32_t>(::paperbox::model::ExportFlag::PageSelection);
    constexpr auto annotations = static_cast<std::uint32_t>(::paperbox::model::ExportFlag::IncludeAnnotations);
    constexpr auto flattened = static_cast<std::uint32_t>(::paperbox::model::ExportFlag::FlattenAnnotations);
    constexpr auto references = static_cast<std::uint32_t>(::paperbox::model::ExportFlag::IncludeReferences);
    if (type == DocumentType::Pdf) {
        return { { "pdf",
                   "application/pdf",
                   { "pdf" },
                   { { .id = ExportProfileId::Native, .supportedFlags = annotations, .includesUnsavedChanges = true },
                     { .id = ExportProfileId::Print,
                       .representation = R::Vector,
                       .supportedFlags = pages,
                       .includesUnsavedChanges = true },
                     { .id = ExportProfileId::Flattened,
                       .representation = R::Vector,
                       .supportedFlags = pages | annotations | flattened,
                       .includesUnsavedChanges = true } } } };
    }
    if (type == DocumentType::Xps)
        return { { "pdf",
                   "application/pdf",
                   { "pdf" },
                   { { .id = ExportProfileId::Print, .representation = R::Vector, .supportedFlags = pages } } } };
    if (!::paperbox::model::isReflowableDocument(type))
        return { };
    std::vector<OutputFormatInfo> formats {
        { "pdf",
          "application/pdf",
          { "pdf" },
          { { .id = ExportProfileId::Print, .representation = R::Vector, .supportedFlags = pages },
            { .id = ExportProfileId::WithReferences,
              .representation = R::Vector,
              .supportedFlags = pages | references },
            { .id = ExportProfileId::SourceWithReferences,
              .representation = R::Vector,
              .content = C::OriginalSource,
              .supportedFlags = pages | references,
              .synchronous = false,
              .asynchronous = true,
              .cancellation = ExportCancellation::DrainAndDiscard } } }
    };
    if (type == DocumentType::Epub)
        formats.push_back({ "azw3",
                            "application/vnd.amazon.mobi8-ebook",
                            { "azw3" },
                            { { .id = ExportProfileId::Converted, .content = C::OriginalSource } } });
    if (type == DocumentType::Kindle)
        formats.push_back({ "epub",
                            "application/epub+zip",
                            { "epub" },
                            { { .id = ExportProfileId::Converted, .content = C::OriginalSource } } });
    if (type == DocumentType::Epub || type == DocumentType::Kindle) {
        formats.push_back({ "md",
                            "text/markdown",
                            { "md", "markdown" },
                            { { .id = ExportProfileId::Converted, .content = C::OriginalSource } } });
        formats.push_back({ "html",
                            "text/html",
                            { "html", "htm" },
                            { { .id = ExportProfileId::Converted, .content = C::OriginalSource } } });
    }
    return formats;
}

} // namespace paperbox::worker::engine
#endif
