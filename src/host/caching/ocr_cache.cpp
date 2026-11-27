// SPDX-FileCopyrightText: 2026 l4rzy <me@23ro.org>
// SPDX-License-Identifier: GPL-3.0-or-later
#include "host/caching/ocr_cache.hpp"
#include "host/caching/cache_file.hpp"
#include "host/caching/encoding.hpp"
#include "host/caching/ocr_constants.hpp"
#include "internal/model/validation_helpers.hpp"
#include <algorithm>
#include <charconv>
#include <cmath>
#include <limits>
#include <paperbox/cache.hpp>
#include <paperbox/ocr.hpp>
#include <zlib.h>

namespace paperbox::host::caching::ocr {
namespace {

using caching::detail::Reader;
using caching::detail::Writer;
constexpr std::size_t MinItemBytes = sizeof(std::uint32_t) + 4 * sizeof(double);
constexpr std::uint32_t LegacyCacheMagic = 0x4f435232; // OCR2: Qt UTF-16 payload

bool isAsciiAlphanumeric(unsigned char c)
{
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9');
}

std::string normalizeComponent(std::string_view input)
{
    if (!::paperbox::model::isValidUtf8(input))
        return {};
    std::string result;
    result.reserve(input.size());
    for (const char value : input) {
        auto c = static_cast<unsigned char>(value);
        const bool allowed = isAsciiAlphanumeric(c) || c == '-' || c == '_' || c == '.' || c >= 128;
        if (!allowed) {
            if (!result.empty() && result.back() != '_')
                result.push_back('_');
            continue;
        }
        if (c >= 'A' && c <= 'Z')
            c += 'a' - 'A';
        result.push_back(static_cast<char>(c));
    }
    const auto begin = result.find_first_not_of("_.");
    if (begin == std::string::npos)
        return {};
    const auto end = result.find_last_not_of("_.") + 1;
    return result.substr(begin, end - begin);
}

bool validBox(const model::TextBox& box)
{
    return std::isfinite(box.left) && std::isfinite(box.top) && std::isfinite(box.right) && std::isfinite(box.bottom) &&
           box.left >= 0 && box.top >= 0 && box.right <= 1 && box.bottom <= 1 && box.left <= box.right &&
           box.top <= box.bottom && model::isValidUtf8(box.text);
}

std::optional<Bytes> decompressItems(std::span<const std::uint8_t> compressed, std::uint32_t rawSize)
{
    Bytes raw(rawSize);
    uLongf outputSize = rawSize;
    uLong inputSize = static_cast<uLong>(compressed.size());
    const int status = ::uncompress2(raw.data(), &outputSize, compressed.data(), &inputSize);
    if (status != Z_OK || outputSize != rawSize || inputSize != compressed.size())
        return std::nullopt;
    return raw;
}

bool readLegacyText(Reader& stream, std::string& text)
{
    std::uint32_t size = 0;
    if (!stream.integer(size))
        return false;
    // Qt serializes a null QString as UINT32_MAX.
    if (size == std::numeric_limits<std::uint32_t>::max())
        return true;
    if (size % sizeof(char16_t) != 0)
        return false;
    const auto bytes = stream.raw(size);
    if (!stream.valid())
        return false;
    Reader utf16(bytes);
    std::u16string units(size / sizeof(char16_t), u'\0');
    for (auto& unit : units)
        utf16.integer(unit);
    try {
        text = std::filesystem::path(units).string();
    } catch (const std::filesystem::filesystem_error&) {
        return false;
    }
    return true;
}

std::optional<std::vector<model::TextBox>> decodeBoxes(std::span<const std::uint8_t> raw, std::uint32_t count,
                                                       bool legacy)
{
    Reader stream(raw);
    std::vector<model::TextBox> boxes;
    boxes.reserve(count);
    for (std::uint32_t i = 0; i < count; ++i) {
        model::TextBox box;
        const bool textRead =
            legacy ? readLegacyText(stream, box.text) : stream.text(box.text, constant::MAX_CACHE_RAW_BYTES);
        if (!textRead || !stream.real(box.left) || !stream.real(box.top) || !stream.real(box.right) ||
            !stream.real(box.bottom) || !validBox(box))
            return std::nullopt;
        boxes.push_back(std::move(box));
    }
    if (!stream.finished())
        return std::nullopt;
    return boxes;
}

std::optional<std::vector<model::TextBox>> loadFile(const std::filesystem::path& path, bool legacy = false)
{
    if (path.empty())
        return {};
    const auto discardInvalidFile = [&] {
        removeInvalid(path);
        return std::nullopt;
    };
    const auto data = readBounded(path, constant::CACHE_HEADER_BYTES + constant::MAX_CACHE_COMPRESSED_BYTES);
    if (!data)
        return discardInvalidFile();

    Reader header(*data);
    std::uint32_t magic = 0, count = 0;
    if (!header.integer(magic) || !header.integer(count) ||
        magic != (legacy ? LegacyCacheMagic : constant::CACHE_MAGIC) || count > constant::MAX_ITEMS_PER_PAGE)
        return discardInvalidFile();
    if (count == 0) {
        if (!header.finished())
            return discardInvalidFile();
        return std::vector<model::TextBox>{};
    }

    // Reject impossible counts before reserving the item vector.
    std::uint32_t rawSize = 0;
    if (!header.integer(rawSize) || rawSize == 0 || rawSize > constant::MAX_CACHE_RAW_BYTES ||
        count > rawSize / MinItemBytes)
        return discardInvalidFile();

    constexpr auto payloadOffset = constant::CACHE_HEADER_BYTES + sizeof(rawSize);
    const auto raw = decompressItems(std::span(*data).subspan(payloadOffset), rawSize);
    if (!raw)
        return discardInvalidFile();
    auto boxes = decodeBoxes(*raw, count, legacy);
    if (!boxes)
        return discardInvalidFile();
    return boxes;
}

std::optional<std::vector<model::TextBox>> loadPage(std::filesystem::path path)
{
    auto result = loadFile(path);
    if (result || path.empty())
        return result;
    auto filename = path.filename().native();
    constexpr std::string_view suffix = "v1.bin";
    filename.replace(filename.size() - suffix.size(), suffix.size(), suffix);
    return loadFile(path.replace_filename(filename), true);
}

} // namespace

std::optional<CacheKey> Cache::normalizeKey(std::string_view documentHash, std::string_view language, int dpi)
{
    if (dpi < 0)
        return std::nullopt;
    auto hash = normalizeComponent(documentHash);
    auto lang = normalizeComponent(language);
    if (hash.empty() || lang.empty())
        return std::nullopt;

    // Strip all recognized suffixes so normalizing an already normalized key
    // is stable. The explicit DPI, or otherwise the rightmost DPI suffix, wins.
    std::string_view base = lang;
    std::optional<int> suffixDpi;
    constexpr std::string_view trainedDataSuffix = ".traineddata";
    for (;;) {
        if (base.ends_with(trainedDataSuffix)) {
            base.remove_suffix(trainedDataSuffix.size());
        } else {
            const auto separator = base.find_last_of('_');
            if (separator == std::string_view::npos || separator == 0 || !base.ends_with("dpi"))
                break;
            const auto digits = base.substr(separator + 1, base.size() - separator - 4);
            int parsed = 0;
            const auto result = std::from_chars(digits.data(), digits.data() + digits.size(), parsed);
            if (result.ec != std::errc{} || result.ptr != digits.data() + digits.size() || parsed < 0)
                break;
            if (!suffixDpi)
                suffixDpi = parsed;
            base = base.substr(0, separator);
        }
        while (!base.empty() && (base.back() == '_' || base.back() == '.'))
            base.remove_suffix(1);
    }
    if (base.empty())
        return std::nullopt;
    return CacheKey{std::move(hash), std::string(base), dpi > 0 ? dpi : suffixDpi.value_or(0)};
}

std::filesystem::path Cache::getCacheFilePath(const std::filesystem::path& root, const CacheKey& key, int page)
{
    if (root.empty() || page < 0)
        return {};
    const auto canonical = normalizeKey(key.documentHash, key.language, key.dpi);
    if (!canonical || *canonical != key)
        return {};
    const auto language = key.dpi > 0 ? key.language + '_' + std::to_string(key.dpi) + "dpi" : key.language;
    return root / OcrDirectory / key.documentHash / ("p" + std::to_string(page) + '_' + language + "v2.bin");
}

std::optional<std::vector<model::TextBox>> Cache::load(const std::filesystem::path& root, const CacheKey& key, int page)
{
    const auto path = getCacheFilePath(root, key, page);
    if (path.empty())
        return {};
    auto result = loadPage(path);
    if (result || key.dpi <= 0)
        return result;
    for (const int dpi : {::paperbox::ocr::AccuracyDpi, ::paperbox::ocr::BalancedDpi}) {
        if (dpi <= key.dpi)
            continue;
        result = loadPage(getCacheFilePath(root, CacheKey{key.documentHash, key.language, dpi}, page));
        if (result)
            return result;
    }
    return {};
}

bool Cache::save(const std::filesystem::path& root, const CacheKey& key, int page,
                 std::span<const model::TextBox> boxes)
{
    const auto path = getCacheFilePath(root, key, page);
    if (path.empty() || boxes.size() > constant::MAX_ITEMS_PER_PAGE)
        return false;
    Writer file(constant::CACHE_HEADER_BYTES + constant::MAX_CACHE_COMPRESSED_BYTES);
    file.integer(constant::CACHE_MAGIC);
    file.integer(static_cast<std::uint32_t>(boxes.size()));
    if (boxes.empty())
        return writeAtomically(path, file.data());
    Writer raw(constant::MAX_CACHE_RAW_BYTES);
    // Both cache formats persist only text and bounds, so endOfLine is transient.
    for (const auto& box : boxes) {
        if (!validBox(box))
            return false;
        raw.text(box.text);
        raw.real(box.left);
        raw.real(box.top);
        raw.real(box.right);
        raw.real(box.bottom);
        if (!raw.valid())
            return false;
    }
    Bytes compressed(
        std::min<std::size_t>(static_cast<std::size_t>(::compressBound(static_cast<uLong>(raw.data().size()))),
                              constant::MAX_CACHE_COMPRESSED_BYTES - 4));
    uLongf size = static_cast<uLongf>(compressed.size());
    if (::compress2(compressed.data(), &size, raw.data().data(), static_cast<uLong>(raw.data().size()), 1) != Z_OK ||
        size > constant::MAX_CACHE_COMPRESSED_BYTES - 4)
        return false;
    file.integer(static_cast<std::uint32_t>(raw.data().size()));
    file.raw(std::span(compressed).first(static_cast<std::size_t>(size)));
    return file.valid() && writeAtomically(path, file.data());
}

} // namespace paperbox::host::caching::ocr

namespace paperbox {

std::optional<std::vector<model::TextBox>> loadCachedOcr(const std::filesystem::path& root,
                                                         std::string_view documentHash, int page,
                                                         std::string_view language, int dpi)
{
    using host::caching::ocr::Cache;
    const auto key = Cache::normalizeKey(documentHash, language, dpi);
    if (!key)
        return std::nullopt;
    return Cache::load(root, *key, page);
}

bool storeCachedOcr(const std::filesystem::path& root, std::string_view documentHash, int page,
                    std::string_view language, int dpi, std::span<const model::TextBox> boxes)
{
    using host::caching::ocr::Cache;
    const auto key = Cache::normalizeKey(documentHash, language, dpi);
    return key && Cache::save(root, *key, page, boxes);
}

} // namespace paperbox
