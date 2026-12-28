// SPDX-FileCopyrightText: 2026 l4rzy <me@23ro.org>
// SPDX-License-Identifier: GPL-3.0-or-later
#include "host/caching/ocr_cache.hpp"
#include "host/caching/cache_file.hpp"
#include "host/caching/encoding.hpp"
#include "host/caching/ocr_constants.hpp"
#include <algorithm>
#include <atomic>
#include <cstdio>
#include <limits>
#include <paperbox/cache.hpp>
#include <thread>
#include <unistd.h>
#include <zlib.h>
#define CHECK(condition)                                                                                               \
    do {                                                                                                               \
        if (!(condition)) {                                                                                            \
            std::fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #condition);                                       \
            return false;                                                                                              \
        }                                                                                                              \
    } while (false)

namespace {
namespace ocr = ::paperbox::host::caching::ocr;
namespace caching = ::paperbox::host::caching;
namespace fs = std::filesystem;
using caching::detail::Writer;
using paperbox::model::TextBox;

struct Directory {
    fs::path path;

    Directory()
    {
        char pattern[] = "/tmp/paperbox-native-ocr-XXXXXX";
        if (auto* name = ::mkdtemp(pattern))
            path = name;
    }

    ~Directory()
    {
        std::error_code error;
        if (!path.empty())
            fs::remove_all(path, error);
    }
};

TextBox item(std::string text = "Café 世界 😀")
{
    return { std::move(text), .1, .2, .8, .9 };
}

bool matches(const std::optional<std::vector<TextBox>>& loaded, const std::vector<TextBox>& expected)
{
    const auto equal = [](const TextBox& a, const TextBox& b) {
        return a.text == b.text && a.left == b.left && a.top == b.top && a.right == b.right && a.bottom == b.bottom
            && a.endOfLine == b.endOfLine;
    };
    return loaded && std::ranges::equal(*loaded, expected, equal);
}

bool keyNormalization()
{
    struct Case {
        std::string hash, lang;
        int dpi;
        std::string expectedHash, expectedLang;
        int expectedDpi;
    };

    const Case cases[] {
        { "ABCDEF", "ENG.traineddata", 300, "abcdef", "eng", 300 },
        { "../Doc\\Hash..", "eng_150dpi.traineddata", 0, "doc_hash", "eng", 150 },
        { "a", "ENG_150dpi.TRAINEDDATA", 225, "a", "eng", 225 },
        { "a", "script/Latin", 0, "a", "script_latin", 0 },
        { "a", "eng+fra", 300, "a", "eng_fra", 300 },
        { "a", "中文", 0, "a", "中文", 0 },
        { "a", "eng__300dpi", 0, "a", "eng", 300 },
        { "a", "eng_.traineddata", 0, "a", "eng", 0 },
        { "a", "eng.traineddata.traineddata", 0, "a", "eng", 0 },
        { "a", "eng_150dpi_300dpi", 0, "a", "eng", 300 },
        { "a", "eng.traineddata_150dpi", 225, "a", "eng", 225 },
        { "a", "eng_150dpi_0dpi", 0, "a", "eng", 0 },
    };
    for (const auto& row : cases) {
        auto key = ocr::Cache::normalizeKey(row.hash, row.lang, row.dpi);
        CHECK(key && key->documentHash == row.expectedHash && key->language == row.expectedLang
              && key->dpi == row.expectedDpi);
        CHECK(ocr::Cache::normalizeKey(key->documentHash, key->language, key->dpi) == key);
    }
    CHECK(!ocr::Cache::normalizeKey("", "eng"));
    CHECK(!ocr::Cache::normalizeKey("../", "eng"));
    CHECK(!ocr::Cache::normalizeKey("a", ""));
    CHECK(!ocr::Cache::normalizeKey("a", "eng", -1));
    CHECK(!ocr::Cache::normalizeKey(std::string(1, char(0xff)), "eng"));
    Directory directory;
    CHECK(!directory.path.empty());
    for (const auto& key : { ocr::CacheKey { "../escape", "eng", 0 },
                             ocr::CacheKey { "a", "../../escape", 0 },
                             ocr::CacheKey { "a", "eng", -1 },
                             ocr::CacheKey { "a", "eng_300dpi", 0 } })
        CHECK(ocr::Cache::getCacheFilePath(directory.path, key, 0).empty());
    const ocr::CacheKey key { "abcdef", "eng", 300 };
    CHECK(ocr::Cache::getCacheFilePath(directory.path, key, 7) == directory.path / "ocr/abcdef/p7_eng_300dpiv2.bin");
    CHECK(ocr::Cache::getCacheFilePath({ }, key, 0).empty());
    CHECK(ocr::Cache::getCacheFilePath(directory.path, key, -1).empty());
    CHECK(!ocr::Cache::load({ }, key, 0));
    CHECK(!ocr::Cache::save({ }, key, 0, { }));
    return true;
}

bool roundTripAndFallback()
{
    Directory directory;
    CHECK(!directory.path.empty());
    const ocr::CacheKey low { "hash", "eng", 150 }, balanced { "hash", "eng", 225 }, high { "hash", "eng", 300 };
    const auto path = ocr::Cache::getCacheFilePath(directory.path, low, 0);
    CHECK(!ocr::Cache::load(directory.path, low, 0));
    CHECK(ocr::Cache::save(directory.path, low, 0, { }));
    CHECK(fs::file_size(path) == 8);
    CHECK(matches(ocr::Cache::load(directory.path, low, 0), { }));
    CHECK(!ocr::Cache::load(directory.path, ocr::CacheKey { "hash", "eng", 100 }, 0));
    const std::vector<TextBox> expected { item(), item(std::string("A\0B", 3)) };
    CHECK(ocr::Cache::save(directory.path, high, 0, expected));
    CHECK(matches(ocr::Cache::load(directory.path, low, 0), { })); // exact empty hit wins
    fs::remove(path);
    CHECK(ocr::Cache::save(directory.path, balanced, 0, std::vector<TextBox> { item("balanced") }));
    CHECK(matches(ocr::Cache::load(directory.path, low, 0), expected)); // 300 before 225
    fs::remove(ocr::Cache::getCacheFilePath(directory.path, high, 0));
    const auto fallback = ocr::Cache::load(directory.path, low, 0);
    CHECK(fallback && fallback->size() == 1 && fallback->front().text == "balanced");
    CHECK(!ocr::Cache::load(directory.path, high, 0));
    CHECK(!ocr::Cache::load(directory.path, ocr::CacheKey { "hash", "fra", 150 }, 0));
    CHECK(!ocr::Cache::load(directory.path, low, 1));
    CHECK(!ocr::Cache::load(directory.path, ocr::CacheKey { "hash", "eng", 0 }, 0));
    CHECK(ocr::Cache::save(directory.path, low, 2, expected));
    auto legacy = ocr::Cache::getCacheFilePath(directory.path, low, 2);
    auto old = legacy.string();
    old.replace(old.find("v2.bin"), 6, "v1.bin");
    fs::rename(legacy, old);
    CHECK(!ocr::Cache::load(directory.path, low, 2));
    return true;
}

caching::Bytes encoded(std::uint32_t count, const caching::Bytes& raw, std::uint32_t magic = ocr::constant::CACHE_MAGIC)
{
    Writer file(ocr::constant::MAX_CACHE_COMPRESSED_BYTES + 8);
    file.integer(magic);
    file.integer(count);
    if (!raw.empty()) {
        file.integer(static_cast<std::uint32_t>(raw.size()));
        caching::Bytes compressed(static_cast<std::size_t>(::compressBound(static_cast<uLong>(raw.size()))));
        uLongf size = static_cast<uLongf>(compressed.size());
        if (::compress2(compressed.data(), &size, raw.data(), static_cast<uLong>(raw.size()), 1) != Z_OK)
            return { };
        file.raw(std::span(compressed).first(static_cast<std::size_t>(size)));
    }
    return file.take();
}

bool publicCacheCompatibility()
{
    Directory directory;
    CHECK(!directory.path.empty());
    constexpr std::uint32_t QtOcrMagic = 0x4f435232;
    const auto root = directory.path;
    const auto legacyDir = root / "ocr" / "hash";
    const std::u16string text = u"Café 世界 😀";
    Writer raw(1024);
    raw.integer(static_cast<std::uint32_t>(text.size() * sizeof(char16_t)));
    for (auto unit : text)
        raw.integer(unit);
    for (double coord : { .1, .2, .8, .9 })
        raw.real(coord);

    struct Case {
        int page;
        const char* file;
        std::uint32_t count;
        caching::Bytes payload;
        std::optional<std::size_t> expectedSize;
    };

    const Case cases[] {
        { 0, "p0_eng_300dpiv1.bin", 1, raw.data(), 1 },
        { 1, "p1_eng_150dpiv1.bin", 0, { }, 0 },
        { 2, "p2_eng_150dpiv1.bin", 2, raw.data(), std::nullopt },
    };
    for (const auto& row : cases) {
        CHECK(caching::writeAtomically(legacyDir / row.file, encoded(row.count, row.payload, QtOcrMagic)));
        const auto hit = paperbox::loadCachedOcr(root, "HASH", row.page, "ENG.traineddata", 150);
        CHECK(hit.has_value() == row.expectedSize.has_value());
        CHECK(fs::exists(legacyDir / row.file) == row.expectedSize.has_value());
        if (hit) {
            CHECK(hit->size() == *row.expectedSize);
            if (!hit->empty()) {
                CHECK(hit->front().text == item().text);
                CHECK(hit->front().left == .1 && hit->front().bottom == .9);
            }
        }
    }
    CHECK(paperbox::storeCachedOcr(root, "HASH", 0, "eng", 150, { }));
    const auto hit = paperbox::loadCachedOcr(root, "HASH", 0, "eng", 150);
    CHECK(hit && hit->empty()); // A native hit beats a higher-resolution legacy hit.
    auto box = item("text");
    box.endOfLine = true;
    CHECK(paperbox::storeCachedOcr(root, "HASH", 0, "eng", 150, std::span(&box, 1)));
    CHECK(matches(paperbox::loadCachedOcr(root, "HASH", 0, "eng", 150), { item("text") }));
    CHECK(!paperbox::loadCachedOcr({ }, "HASH", 0, "eng", 150));
    CHECK(!paperbox::storeCachedOcr({ }, "HASH", 0, "eng", 150, { }));
    return true;
}

bool corruptEntriesAndBounds()
{
    Directory directory;
    CHECK(!directory.path.empty());
    const ocr::CacheKey key { "hash", "eng", 0 };
    const auto path = ocr::Cache::getCacheFilePath(directory.path, key, 0);
    CHECK(ocr::Cache::save(directory.path, key, 0, std::vector<TextBox> { item() }));
    const auto valid = caching::readBounded(path, 1024 * 1024);
    CHECK(valid && valid->size() > 12);
    for (int fault = 0; fault < 10; ++fault) {
        auto data = *valid;
        switch (fault) {
        case 0:
            data[3] = '2';
            break; // old magic
        case 1:
            data[4] = 0x7f;
            break; // count limit
        case 2:
            std::fill(data.begin() + 4, data.begin() + 8, 0);
            break; // empty + payload
        case 3:
            data.resize(11);
            break; // truncated raw-size prefix
        case 4:
            data[8] = 0x7f;
            break; // declared raw size exceeds limit
        case 5:
            data[11] ^= 1;
            break; // raw size mismatch
        case 6:
            data.back() ^= 1;
            break; // bad checksum
        case 7:
            data.pop_back();
            break;
        case 8:
            data.push_back(0);
            break; // trailing compressed bytes
        case 9:
            data.resize(8 + ocr::constant::MAX_CACHE_COMPRESSED_BYTES + 1);
            break;
        }
        CHECK(caching::writeAtomically(path, data));
        CHECK(!ocr::Cache::load(directory.path, key, 0) && !fs::exists(path));
    }
    for (int fault = 0; fault < 5; ++fault) {
        Writer raw(1024);
        raw.text(fault == 0 ? std::string(1, char(0xff)) : "x");
        raw.real(fault == 1 ? std::numeric_limits<double>::quiet_NaN() : .1);
        raw.real(.2);
        raw.real(fault == 2 ? .05 : .8);
        raw.real(fault == 3 ? 1.1 : .9);
        if (fault == 4)
            raw.integer<std::uint8_t>(0);
        CHECK(caching::writeAtomically(path, encoded(1, raw.data())));
        CHECK(!ocr::Cache::load(directory.path, key, 0) && !fs::exists(path));
    }
    const auto previous = std::vector<TextBox> { item("keep") };
    CHECK(ocr::Cache::save(directory.path, key, 0, previous));
    auto invalid = item();
    invalid.left = std::numeric_limits<double>::infinity();
    CHECK(!ocr::Cache::save(directory.path, key, 0, std::vector<TextBox> { invalid }));
    CHECK(matches(ocr::Cache::load(directory.path, key, 0), previous));
    std::vector<TextBox> tooMany(ocr::constant::MAX_ITEMS_PER_PAGE + 1);
    CHECK(!ocr::Cache::save(directory.path, key, 0, tooMany));
    CHECK(matches(ocr::Cache::load(directory.path, key, 0), previous));
    auto oversized = item();
    oversized.text.resize(ocr::constant::MAX_CACHE_RAW_BYTES, 'x');
    CHECK(!ocr::Cache::save(directory.path, key, 0, std::vector<TextBox> { std::move(oversized) }));
    CHECK(matches(ocr::Cache::load(directory.path, key, 0), previous));
    auto random = item();
    random.text.resize(10 * 1024 * 1024);
    std::uint64_t state = 1;
    for (auto& value : random.text) {
        state ^= state << 13;
        state ^= state >> 7;
        state ^= state << 17;
        value = static_cast<char>(state & 0x7f);
    }
    CHECK(!ocr::Cache::save(directory.path, key, 0, std::vector<TextBox> { std::move(random) }));
    CHECK(matches(ocr::Cache::load(directory.path, key, 0), previous));
    fs::remove(path);
    const auto outside = directory.path / "outside";
    CHECK(caching::writeAtomically(outside, { }));
    fs::create_symlink(outside, path);
    CHECK(!ocr::Cache::load(directory.path, key, 0) && !fs::exists(path));
    CHECK(fs::exists(outside));
    return true;
}

bool concurrentPublication()
{
    Directory directory;
    CHECK(!directory.path.empty());
    const ocr::CacheKey key { "hash", "eng", 300 };
    std::atomic<bool> valid = true;
    {
        std::vector<std::jthread> threads;
        for (int i = 0; i < 4; ++i)
            threads.emplace_back([&, i] {
                for (int attempt = 0; attempt < 8; ++attempt) {
                    if (!ocr::Cache::save(directory.path, key, 0, std::vector<TextBox> { item(std::to_string(i)) }))
                        valid = false;
                    const auto loaded = ocr::Cache::load(directory.path, key, 0);
                    if (!loaded || loaded->size() != 1 || loaded->front().text.size() != 1)
                        valid = false;
                }
            });
    }
    CHECK(valid);
    return true;
}

} // namespace

int main()
{
    return keyNormalization() && roundTripAndFallback() && publicCacheCompatibility() && corruptEntriesAndBounds()
            && concurrentPublication()
        ? 0
        : 1;
}
