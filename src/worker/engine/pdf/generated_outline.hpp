// SPDX-FileCopyrightText: 2026 l4rzy <me@23ro.org>
// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef PAPERBOX_WORKER_PDF_GENERATED_OUTLINE_HPP
#define PAPERBOX_WORKER_PDF_GENERATED_OUTLINE_HPP

#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include <paperbox/model/types.hpp>

namespace paperbox::worker::engine {

inline constexpr std::size_t MaxGeneratedOutlineNodes = 5000;
inline constexpr std::size_t MaxGeneratedHeadingBytes = 160;

struct HeadingNumber {
    std::vector<unsigned> components;
};

std::optional<HeadingNumber> parseHeading(std::string_view text);

/// Native page text in reading coordinates. Size/font describe the dominant
/// glyph style, so superscripts and inline emphasis cannot inflate a heading.
struct OutlineLine {
    std::string text;
    std::string fontFamily;
    double size = 0;
    double boldFraction = 0;
    bool monospaced = false;
    int page = 0;
    int block = -1; // Native text block ID, scoped to the page; -1 when unavailable.
    double left = 0;
    double top = 0;
    double right = 0;
    double bottom = 0;
    double pageWidth = 0;
    double pageHeight = 0;
    ::paperbox::model::Viewport viewport;
};

/// Reconstructs printed contents when corroborated by body headings; otherwise
/// infers headings from document typography and explicit numbering.
std::vector<::paperbox::model::OutlineNode> buildGeneratedOutline(std::vector<OutlineLine> lines);

} // namespace paperbox::worker::engine
#endif
