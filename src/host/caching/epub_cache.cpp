// SPDX-FileCopyrightText: 2026 l4rzy <me@23ro.org>
// SPDX-License-Identifier: GPL-3.0-or-later
#include "host/caching/epub_cache.hpp"
#include "host/caching/encoding.hpp"
#include "internal/model/validation_helpers.hpp"
#include "internal/protocol/compat.hpp"
#include "internal/protocol/limits.hpp"

#include "internal/model/limits.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <sha256.h>
#include <sys/stat.h>
#include <zlib.h>

namespace paperbox::host::caching::epub {
namespace {

using detail::Reader;
using detail::Writer;
constexpr std::uint32_t V3Magic = 0x45504133, V3Version = 3;
constexpr std::uint32_t LayoutRevision = 15;
constexpr std::size_t V3HeaderBytes = 16;
constexpr std::size_t MaxAcceleratorBytes = ::paperbox::internal::protocol::limit::MaxEpubAcceleratorBytes;
constexpr std::size_t MaxOutlineCompressedBytes = 8 * 1024 * 1024;
constexpr std::size_t MaxOutlineRawBytes = 64 * 1024 * 1024;
constexpr std::size_t MaxCacheBytes = V3HeaderBytes + 2 * 8 + MaxAcceleratorBytes + MaxOutlineCompressedBytes;
constexpr std::uint32_t AcceleratorSection = 1, OutlineSection = 2;
constexpr std::size_t MaxOutlineDepth = 64, MaxOutlineNodes = 50'000;

bool isValidNode(const ::paperbox::model::OutlineNode& node)
{
    const auto& viewport = node.link.viewport;
    return node.title.size() <= ::paperbox::limit::MaxTextBytes
        && node.link.uri.size() <= ::paperbox::limit::MaxTextBytes && ::paperbox::model::isValidUtf8(node.title)
        && ::paperbox::model::isValidUtf8(node.link.uri) && viewport.page >= -1 && std::isfinite(viewport.normalizedX)
        && std::isfinite(viewport.normalizedY);
}

bool writeNodes(Writer& stream,
                const std::vector<::paperbox::model::OutlineNode>& nodes,
                std::size_t depth,
                std::size_t& total)
{
    if ((!nodes.empty() && depth > MaxOutlineDepth) || nodes.size() > MaxOutlineNodes - total)
        return false;
    total += nodes.size();
    stream.integer(static_cast<std::uint32_t>(nodes.size()));
    for (const auto& node : nodes) {
        if (!isValidNode(node))
            return false;
        stream.text(node.title);
        stream.integer<std::uint8_t>(node.open ? 1 : 0);
        stream.integer<std::uint8_t>(node.link.external ? 1 : 0);
        stream.text(node.link.uri);
        stream.integer(node.link.viewport.page);
        stream.real(node.link.viewport.normalizedX);
        stream.real(node.link.viewport.normalizedY);
        stream.integer(node.link.viewport.coordinateMask);
        stream.integer<std::uint8_t>(node.link.valid ? 1 : 0);
        if (!stream.valid() || !writeNodes(stream, node.children, depth + 1, total))
            return false;
    }
    return stream.valid();
}

bool readNodes(Reader& stream,
               std::vector<::paperbox::model::OutlineNode>& nodes,
               std::size_t depth,
               std::size_t& total)
{
    std::uint32_t count = 0;
    if (!stream.integer(count) || (count > 0 && depth > MaxOutlineDepth) || count > MaxOutlineNodes - total)
        return false;
    total += count;
    nodes.reserve(count);
    for (std::uint32_t i = 0; i < count; ++i) {
        ::paperbox::model::OutlineNode node;
        std::uint8_t open = 0, external = 0, valid = 0;
        if (!stream.text(node.title, ::paperbox::limit::MaxTextBytes) || !stream.integer(open)
            || !stream.integer(external) || open > 1 || external > 1
            || !stream.text(node.link.uri, ::paperbox::limit::MaxTextBytes) || !stream.integer(node.link.viewport.page)
            || !stream.real(node.link.viewport.normalizedX) || !stream.real(node.link.viewport.normalizedY)
            || !stream.integer(node.link.viewport.coordinateMask) || !stream.integer(valid) || valid > 1
            || !isValidNode(node))
            return false;
        node.open = open != 0;
        node.link.external = external != 0;
        node.link.valid = valid != 0;
        if (!readNodes(stream, node.children, depth + 1, total))
            return false;
        nodes.push_back(std::move(node));
    }
    return true;
}

std::optional<Bytes> serializeOutline(const std::vector<::paperbox::model::OutlineNode>& nodes)
{
    Writer raw(MaxOutlineRawBytes);
    std::size_t total = 0;
    if (!writeNodes(raw, nodes, 0, total))
        return std::nullopt;
    // Preserve qCompress's four-byte big-endian raw-size prefix and level 1 zlib stream.
    Bytes compressed(
        4
        + std::min<std::size_t>(static_cast<std::size_t>(::compressBound(static_cast<uLong>(raw.data().size()))),
                                MaxOutlineCompressedBytes - 4));
    uLongf length = static_cast<uLongf>(compressed.size() - 4);
    if (::compress2(compressed.data() + 4, &length, raw.data().data(), static_cast<uLong>(raw.data().size()), 1) != Z_OK
        || length + 4 > MaxOutlineCompressedBytes)
        return std::nullopt;
    Writer header(4);
    header.integer(static_cast<std::uint32_t>(raw.data().size()));
    std::copy(header.data().begin(), header.data().end(), compressed.begin());
    compressed.resize(static_cast<std::size_t>(length) + 4);
    return compressed;
}

std::optional<std::vector<::paperbox::model::OutlineNode>> deserializeOutline(std::span<const std::uint8_t> compressed)
{
    if (compressed.size() < 4 || compressed.size() > MaxOutlineCompressedBytes)
        return std::nullopt;
    Reader prefix(compressed.first(4));
    std::uint32_t size = 0;
    if (!prefix.integer(size) || size == 0 || size > MaxOutlineRawBytes)
        return std::nullopt;
    Bytes raw(size);
    uLongf length = size;
    uLong inputSize = static_cast<uLong>(compressed.size() - 4);
    if (::uncompress2(raw.data(), &length, compressed.data() + 4, &inputSize) != Z_OK || length != size
        || inputSize != compressed.size() - 4)
        return std::nullopt;
    Reader stream(raw);
    std::vector<::paperbox::model::OutlineNode> nodes;
    std::size_t total = 0;
    if (!readNodes(stream, nodes, 0, total) || !stream.finished())
        return std::nullopt;
    return nodes;
}

bool readV3(std::span<const std::uint8_t> data, CacheEntry& entry)
{
    Reader stream(data);
    std::uint32_t magic = 0, version = 0, count = 0, payloadSize = 0;
    if (!stream.integer(magic) || !stream.integer(version) || !stream.integer(count) || !stream.integer(payloadSize)
        || magic != V3Magic || version != V3Version || count == 0 || count > 2
        || payloadSize > MaxCacheBytes - V3HeaderBytes || data.size() != V3HeaderBytes + payloadSize)
        return false;
    for (std::uint32_t i = 0; i < count; ++i) {
        std::uint32_t type = 0, size = 0;
        if (!stream.integer(type) || !stream.integer(size))
            return false;
        const auto bytes = stream.raw(size);
        if (!stream.valid())
            return false;
        if (type == AcceleratorSection) {
            if (entry.accelerator || size == 0 || size > MaxAcceleratorBytes)
                return false;
            entry.accelerator = Bytes(bytes.begin(), bytes.end());
        } else if (type == OutlineSection) {
            if (entry.outline)
                return false;
            entry.outline = deserializeOutline(bytes);
            if (!entry.outline)
                return false;
        } else {
            return false;
        }
    }
    return stream.finished();
}

bool saveEntry(const std::filesystem::path& path, const CacheEntry& entry)
{
    if (!entry.accelerator && !entry.outline)
        return false;
    if (entry.accelerator && (entry.accelerator->empty() || entry.accelerator->size() > MaxAcceleratorBytes))
        return false;
    Writer sections(MaxCacheBytes - V3HeaderBytes);
    if (entry.accelerator) {
        sections.integer(AcceleratorSection);
        sections.bytes(*entry.accelerator);
    }
    if (entry.outline) {
        const auto outline = serializeOutline(*entry.outline);
        if (!outline)
            return false;
        sections.integer(OutlineSection);
        sections.bytes(*outline);
    }
    if (!sections.valid())
        return false;
    Writer data(MaxCacheBytes);
    data.integer(V3Magic);
    data.integer(V3Version);
    data.integer(static_cast<std::uint32_t>(entry.accelerator.has_value())
                 + static_cast<std::uint32_t>(entry.outline.has_value()));
    data.bytes(sections.data());
    return data.valid() && writeAtomically(path, data.data());
}

} // namespace

Bytes Cache::layoutKey(const ::paperbox::model::DocumentSettings& settings)
{
    SHA256_CTX hash;
    std::array<std::uint8_t, SHA256_DIGEST_LENGTH> digest;
    SHA256_Init(&hash);
    const auto& css = settings.epub.customCssBase64;
    SHA256_Update(&hash, reinterpret_cast<const std::uint8_t*>(css.data()), css.size());
    SHA256_Final(digest.data(), &hash);

    Writer key(64);
    key.integer(LayoutRevision);
    key.integer(settings.epub.fontSize);
    key.integer(static_cast<std::uint8_t>(settings.epub.lineSpacing));
    key.integer(static_cast<std::uint8_t>(settings.epub.pageSize));
    key.integer(static_cast<std::uint8_t>(settings.epub.fontFamily));
    key.integer(static_cast<std::uint8_t>(settings.epub.ignoreBuiltinCss));
    key.bytes(digest);
    return key.take();
}

std::filesystem::path Cache::cacheFilePath(const std::filesystem::path& root,
                                           const std::filesystem::path& path,
                                           const ::paperbox::model::DocumentSettings& settings)
{
    if (root.empty() || path.empty() || path.native().find('\0') != std::filesystem::path::string_type::npos)
        return { };
    std::error_code error;
    const auto canonicalPath = std::filesystem::canonical(path, error);
    struct stat info { };
    if (error || ::stat(canonicalPath.c_str(), &info) != 0 || !S_ISREG(info.st_mode) || info.st_size < 0)
        return { };

    std::u16string utf16Path;
    try {
        utf16Path = canonicalPath.u16string();
    } catch (const std::filesystem::filesystem_error&) {
        return { };
    }
    if (utf16Path.size() > std::numeric_limits<std::uint32_t>::max() / sizeof(char16_t))
        return { };

    // The upstream stream encodes a QString as its byte length and UTF-16 code units.
    Writer key(std::numeric_limits<std::uint32_t>::max());
    key.text(::paperbox::PAPERBOX_ENGINE_CACHE_ID);
    key.integer(static_cast<std::uint32_t>(utf16Path.size() * sizeof(char16_t)));
    for (const auto unit : utf16Path)
        key.integer(unit);
    key.integer(static_cast<std::uint64_t>(info.st_size));
    key.bytes(layoutKey(settings));
    if (!key.valid())
        return { };

    std::array<char, SHA256_DIGEST_STRING_LENGTH> digest;
    SHA256_Data(key.data().data(), key.data().size(), digest.data());
    return root / EpubAcceleratorDirectory / (std::string(digest.data()) + ".bin");
}

std::optional<CacheEntry> Cache::loadAt(const std::filesystem::path& path)
{
    auto bytes = readBounded(path, MaxCacheBytes);
    if (!bytes)
        return std::nullopt;
    CacheEntry entry;
    if (!readV3(*bytes, entry)) {
        removeInvalid(path);
        return std::nullopt;
    }
    return entry;
}

bool Cache::saveAcceleratorAt(const std::filesystem::path& path, std::span<const std::uint8_t> bytes)
{
    if (path.empty() || bytes.empty() || bytes.size() > MaxAcceleratorBytes)
        return false;
    auto entry = loadAt(path).value_or(CacheEntry { });
    if (entry.accelerator && std::ranges::equal(*entry.accelerator, bytes))
        return true;
    entry.accelerator = Bytes(bytes.begin(), bytes.end());
    return saveEntry(path, entry);
}

bool Cache::saveOutlineAt(const std::filesystem::path& path, const std::vector<::paperbox::model::OutlineNode>& nodes)
{
    if (path.empty())
        return false;
    auto entry = loadAt(path).value_or(CacheEntry { });
    entry.outline = nodes;
    return saveEntry(path, entry);
}

} // namespace paperbox::host::caching::epub
