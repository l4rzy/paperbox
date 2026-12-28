// SPDX-FileCopyrightText: 2026 l4rzy <me@23ro.org>
// SPDX-License-Identifier: GPL-3.0-or-later

#include "internal/model/export.hpp"
#include "internal/model/limits.hpp"

#include <algorithm>

namespace paperbox::model {

bool isValidExportOptions(const ExportOptions& options, std::string_view* reason) noexcept
{
    const auto fail = [&](std::string_view text) {
        if (reason)
            *reason = text;
        return false;
    };
    constexpr auto knownFlags = static_cast<std::uint32_t>(ExportFlag::PageSelection)
        | static_cast<std::uint32_t>(ExportFlag::IncludeAnnotations)
        | static_cast<std::uint32_t>(ExportFlag::FlattenAnnotations)
        | static_cast<std::uint32_t>(ExportFlag::IncludeReferences);
    if (options.formatId.empty() || options.formatId.size() > 128 || options.formatId.find('\0') != std::string::npos)
        return fail("invalid export format identifier");
    if (options.profileId == ExportProfileId::Invalid || options.profileId > ExportProfileId::Converted)
        return fail("invalid export profile identifier");
    if (options.flags & ~knownFlags)
        return fail("unknown export flags");
    if (options.pages.size() > ::paperbox::limit::MaxExportPages)
        return fail("too many export pages");
    if (std::any_of(options.pages.begin(), options.pages.end(), [](auto page) { return page < 0; }))
        return fail("negative export page");
    return true;
}

const ExportProfile* findExportProfile(const std::vector<OutputFormatInfo>& formats,
                                       const ExportOptions& options,
                                       bool asynchronous,
                                       std::int32_t pageCount,
                                       std::string* error)
{
    const auto fail = [&](std::string_view text) -> const ExportProfile* {
        if (error)
            *error = text;
        return nullptr;
    };
    std::string_view reason;
    if (!isValidExportOptions(options, &reason))
        return fail(reason);
    if (pageCount < 0 || options.pages.size() > static_cast<std::size_t>(pageCount)
        || std::any_of(options.pages.begin(), options.pages.end(), [&](auto p) { return p >= pageCount; }))
        return fail("export page selection is out of range");
    const auto format =
        std::find_if(formats.begin(), formats.end(), [&](const auto& f) { return f.id == options.formatId; });
    if (format == formats.end())
        return fail("unsupported export format");
    const auto profile = std::find_if(
        format->profiles.begin(), format->profiles.end(), [&](const auto& p) { return p.id == options.profileId; });
    if (profile == format->profiles.end())
        return fail("unsupported export profile");
    if (asynchronous ? !profile->asynchronous : !profile->synchronous)
        return fail("unsupported export execution mode");
    if ((options.flags & ~profile->supportedFlags)
        || (!options.pages.empty()
            && !(profile->supportedFlags & static_cast<std::uint32_t>(ExportFlag::PageSelection))))
        return fail("unsupported export options");
    return &*profile;
}

} // namespace paperbox::model
