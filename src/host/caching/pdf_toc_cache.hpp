// SPDX-FileCopyrightText: 2026 l4rzy <me@23ro.org>
// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef PAPERBOX_HOST_PDF_TOC_CACHE_HPP
#define PAPERBOX_HOST_PDF_TOC_CACHE_HPP

#include <filesystem>
#include <optional>
#include <paperbox/model/types.hpp>
#include <vector>

namespace paperbox::host::caching::pdf {

/// Hashes the open source with pread, leaving MuPDF's shared FD offset intact.
/// Algorithm revisions change the namespace and invalidate old results.
std::filesystem::path tocCachePath(const std::filesystem::path& root, int sourceFd);
std::optional<std::vector<::paperbox::model::OutlineNode>> loadToc(const std::filesystem::path& cachePath,
                                                                   int pageCount);
bool saveToc(const std::filesystem::path& cachePath,
             int pageCount,
             const std::vector<::paperbox::model::OutlineNode>& nodes);

} // namespace paperbox::host::caching::pdf
#endif
