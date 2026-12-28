// SPDX-FileCopyrightText: 2026 l4rzy <me@23ro.org>
// SPDX-License-Identifier: GPL-3.0-or-later
#include "host/caching/cache_file.hpp"
#include "host/caching/encoding.hpp"
#include "host/caching/epub_cache.hpp"
#include "host/caching/pdf_toc_cache.hpp"
#include "host/io/output_file.hpp"
#include "internal/model/limits.hpp"
#include "internal/protocol/limits.hpp"
#define XXH_INLINE_ALL
#include <xxhash/xxhash.h>
#undef XXH_INLINE_ALL

#include <algorithm>
#include <array>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <limits>
#include <paperbox/cache.hpp>
#include <string_view>
#include <sys/stat.h>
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

std::size_t readLimit = 0;
bool interruptNextRead = false;

} // namespace

extern "C" ssize_t __real_pread(int fd, void* buffer, size_t count, off_t offset);

extern "C" ssize_t __wrap_pread(int fd, void* buffer, size_t count, off_t offset)
{
    if (interruptNextRead) {
        interruptNextRead = false;
        errno = EINTR;
        return -1;
    }
    return __real_pread(fd, buffer, readLimit ? std::min(count, readLimit) : count, offset);
}

namespace {

using namespace paperbox;
namespace Cache = ::paperbox::host::caching;
namespace epub = Cache::epub;
namespace pdf = Cache::pdf;
namespace fs = std::filesystem;

struct Directory {
    fs::path path;

    Directory()
    {
        char name[] = "/tmp/paperbox-cache-XXXXXX";
        if (auto* directory = ::mkdtemp(name))
            path = directory;
    }

    ~Directory()
    {
        std::error_code error;
        if (!path.empty())
            fs::remove_all(path, error);
    }
};

::paperbox::model::OutlineNode node()
{
    ::paperbox::model::OutlineNode result;
    result.title = "1 Introduction";
    result.link.valid = true;
    result.link.viewport = { 1, .25, .5, 3 };
    return result;
}

bool epubLayoutDigest()
{
    struct Case {
        const char* css;
        std::array<std::uint8_t, 32> digest;
    };

    for (const auto& row : { Case { "", { 0xe3, 0xb0, 0xc4, 0x42, 0x98, 0xfc, 0x1c, 0x14, 0x9a, 0xfb, 0xf4,
                                          0xc8, 0x99, 0x6f, 0xb9, 0x24, 0x27, 0xae, 0x41, 0xe4, 0x64, 0x9b,
                                          0x93, 0x4c, 0xa4, 0x95, 0x99, 0x1b, 0x78, 0x52, 0xb8, 0x55 } },
                             Case { "YQ==", { 0xff, 0x6c, 0x0e, 0x5a, 0x7b, 0x16, 0xbb, 0x61, 0x59, 0xc1, 0xa6,
                                              0xa4, 0xe8, 0x6c, 0x55, 0xfb, 0x08, 0x8a, 0x5b, 0x00, 0xf8, 0xfe,
                                              0x9c, 0x54, 0xde, 0xfd, 0x72, 0xe3, 0x02, 0x77, 0x86, 0xf8 } } }) {
        ::paperbox::model::DocumentSettings settings;
        settings.epub.customCssBase64 = row.css;
        const auto layout = epub::Cache::layoutKey(settings);
        CHECK(layout.size() == 48);
        CHECK(std::equal(row.digest.begin(), row.digest.end(), layout.begin() + 16));
    }
    return true;
}

bool identitiesAndSections()
{
    Directory directory;
    CHECK(!directory.path.empty());
    const auto source = directory.path / "book.epub";
    Cache::Bytes content(2 * 65536 + 10, 'a');
    CHECK(Cache::writeAtomically(source, content));
    ::paperbox::model::DocumentSettings settings;
    const auto path = epub::Cache::cacheFilePath(directory.path, source, settings);
    CHECK(!path.empty());
    CHECK(epub::Cache::cacheFilePath({ }, source, settings).empty());
    CHECK(epub::Cache::cacheFilePath(directory.path / "other", source, settings) != path);
    for (int field = 0; field < 6; ++field) {
        auto changed = settings;
        switch (field) {
        case 0:
            ++changed.epub.fontSize;
            break;
        case 1:
            changed.epub.pageSize = ::paperbox::model::EpubPageSize::Letter;
            break;
        case 2:
            changed.epub.fontFamily = static_cast<::paperbox::model::EpubFontFamily>(1);
            break;
        case 3:
            changed.epub.customCssBase64 = "YQ==";
            break;
        case 4:
            changed.epub.lineSpacing = ::paperbox::model::EpubLineSpacing::Dense;
            break;
        case 5:
            changed.epub.ignoreBuiltinCss = true;
            break;
        }
        CHECK(epub::Cache::cacheFilePath(directory.path, source, changed) != path);
    }
    settings.documentTheme = ::paperbox::model::DocumentTheme::Dark;
    CHECK(epub::Cache::cacheFilePath(directory.path, source, settings) == path);
    const Cache::Bytes accelerator { 1, 2, 3 };
    CHECK(epub::Cache::saveAcceleratorAt(path, accelerator));
    const auto oldTime = fs::file_time_type::clock::now() - std::chrono::hours(24);
    fs::last_write_time(path, oldTime);
    const auto storedTime = fs::last_write_time(path);
    CHECK(epub::Cache::saveAcceleratorAt(path, accelerator));
    CHECK(fs::last_write_time(path) == storedTime);
    CHECK(epub::Cache::saveOutlineAt(path, { node() }));
    auto entry = epub::Cache::loadAt(path);
    CHECK(entry && entry->accelerator == accelerator && entry->outline->front().title == node().title);
    CHECK(epub::Cache::saveOutlineAt(path, { }));
    CHECK(epub::Cache::saveAcceleratorAt(path, Cache::Bytes { 9 }));
    entry = epub::Cache::loadAt(path);
    CHECK(entry && entry->outline && entry->outline->empty() && *entry->accelerator == Cache::Bytes { 9 });
    CHECK(Cache::writeAtomically(source, content));
    CHECK(epub::Cache::cacheFilePath(directory.path, source, settings) == path);
    return true;
}

bool rejectsCorruptContainers()
{
    Directory directory;
    CHECK(!directory.path.empty());
    const auto path = directory.path / "entry.bin";
    CHECK(epub::Cache::saveOutlineAt(path, { node() }));
    auto valid = Cache::readBounded(path, 1024 * 1024);
    CHECK(valid && valid->size() > 30);
    enum class Fault {
        Magic,
        Version,
        EmptySections,
        TooManySections,
        UnknownSection,
        Length,
        Truncated,
        Trailing,
        TrailingCompressed,
        RawSizeZero,
        RawSizeOversize,
        Checksum
    };
    for (auto fault : { Fault::Magic,
                        Fault::Version,
                        Fault::EmptySections,
                        Fault::TooManySections,
                        Fault::UnknownSection,
                        Fault::Length,
                        Fault::Truncated,
                        Fault::Trailing,
                        Fault::TrailingCompressed,
                        Fault::RawSizeZero,
                        Fault::RawSizeOversize,
                        Fault::Checksum }) {
        auto bytes = *valid;
        switch (fault) {
        case Fault::Magic:
            bytes[0] = 0;
            break;
        case Fault::Version:
            bytes[7] = 4;
            break;
        case Fault::EmptySections:
            bytes[11] = 0;
            break;
        case Fault::TooManySections:
            bytes[11] = 3;
            break;
        case Fault::UnknownSection:
            bytes[19] = 99;
            break;
        case Fault::Length:
            bytes[20] = 0x7f;
            break;
        case Fault::Truncated:
            bytes.pop_back();
            break;
        case Fault::Trailing:
            bytes.push_back(0);
            break;
        case Fault::TrailingCompressed: {
            bytes.push_back(0);
            const auto setSize = [&](std::size_t offset, std::size_t size) {
                Cache::detail::Writer field(4);
                field.integer(static_cast<std::uint32_t>(size));
                std::ranges::copy(field.data(), std::span(bytes).subspan(offset).begin());
            };
            setSize(12, bytes.size() - 16);
            setSize(20, bytes.size() - 24);
            break;
        }
        case Fault::RawSizeZero:
            std::fill(bytes.begin() + 24, bytes.begin() + 28, 0);
            break;
        case Fault::RawSizeOversize:
            bytes[24] = 5;
            break;
        case Fault::Checksum:
            bytes.back() ^= 1;
            break;
        }
        CHECK(Cache::writeAtomically(path, bytes));
        CHECK(!epub::Cache::loadAt(path) && !fs::exists(path));
    }
    CHECK(!epub::Cache::saveAcceleratorAt(path, { }));
    CHECK(!epub::Cache::saveAcceleratorAt(
        path, Cache::Bytes(::paperbox::internal::protocol::limit::MaxEpubAcceleratorBytes + 1)));
    CHECK(!epub::Cache::saveOutlineAt(path, std::vector<::paperbox::model::OutlineNode>(50001)));
    auto oversized = node();
    oversized.title.resize(::paperbox::limit::MaxTextBytes + 1);
    CHECK(!epub::Cache::saveOutlineAt(path, { oversized }));
    auto deep = node();
    for (int depth = 0; depth < 66; ++depth) {
        ::paperbox::model::OutlineNode parent;
        parent.children.push_back(std::move(deep));
        deep = std::move(parent);
    }
    CHECK(!epub::Cache::saveOutlineAt(path, { deep }));
    return true;
}

bool pdfFileFingerprints()
{
    Directory directory;
    CHECK(!directory.path.empty());
    const auto path = directory.path / "source.pdf";
    for (std::size_t size : { 0u, 1u, 65535u, 65536u, 65537u, 131072u, 131073u }) {
        Cache::Bytes bytes(size);
        for (std::size_t i = 0; i < size; ++i)
            bytes[i] = static_cast<std::uint8_t>(i);
        CHECK(Cache::writeAtomically(path, bytes));
        auto source = ::paperbox::InputFile::open(path);
        CHECK(source && ::lseek(source->descriptor(), 3, SEEK_SET) == 3);
        const auto key = pdf::tocCachePath(directory.path, source->descriptor());
        readLimit = 4093;
        interruptNextRead = true;
        const auto shortReads = pdf::tocCachePath(directory.path, source->descriptor());
        readLimit = 0;
        interruptNextRead = false;
        CHECK(shortReads == key);
        constexpr char domain[] = "pdf-generated-toc-v9";
        std::string hashed(domain, sizeof(domain));
        hashed.append(bytes.begin(), bytes.end());
        XXH128_canonical_t expected;
        XXH128_canonicalFromHash(&expected, XXH3_128bits(hashed.data(), hashed.size()));
        std::string filename;
        constexpr char hex[] = "0123456789abcdef";
        for (const auto byte : expected.digest) {
            filename.push_back(hex[byte >> 4]);
            filename.push_back(hex[byte & 0x0f]);
        }
        filename += ".bin";
        CHECK(key.filename() == filename && ::lseek(source->descriptor(), 0, SEEK_CUR) == 3);
        if (size) {
            bytes[size / 2] ^= 1;
            CHECK(Cache::writeAtomically(path, bytes));
            auto changed = ::paperbox::InputFile::open(path);
            CHECK(changed && pdf::tocCachePath(directory.path, changed->descriptor()) != key);
        }
    }
    return true;
}

bool validatesEpubOutlineRecords()
{
    Directory directory;
    CHECK(!directory.path.empty());
    const auto path = directory.path / "outline.bin";
    enum class Fault { TitleUtf8, UriUtf8, Page, X, Y };
    for (const auto fault : { Fault::TitleUtf8, Fault::UriUtf8, Fault::Page, Fault::X, Fault::Y }) {
        auto invalid = node();
        switch (fault) {
        case Fault::TitleUtf8:
            invalid.title = std::string(1, char(0xff));
            break;
        case Fault::UriUtf8:
            invalid.link.uri = std::string(1, char(0xff));
            break;
        case Fault::Page:
            invalid.link.viewport.page = -2;
            break;
        case Fault::X:
            invalid.link.viewport.normalizedX = std::numeric_limits<double>::infinity();
            break;
        case Fault::Y:
            invalid.link.viewport.normalizedY = std::numeric_limits<double>::quiet_NaN();
            break;
        }
        CHECK(epub::Cache::saveOutlineAt(path, { node() }));
        CHECK(!epub::Cache::saveOutlineAt(path, { invalid }));
        const auto preserved = epub::Cache::loadAt(path);
        CHECK(preserved && preserved->outline && preserved->outline->size() == 1);
        CHECK(preserved->outline->front().title == node().title);

        // Build an invalid record independently to exercise the read boundary.
        Cache::detail::Writer raw(1024);
        raw.integer(std::uint32_t(1));
        raw.text(invalid.title);
        raw.integer(std::uint8_t(0));
        raw.integer(std::uint8_t(0));
        raw.text(invalid.link.uri);
        raw.integer(invalid.link.viewport.page);
        raw.real(invalid.link.viewport.normalizedX);
        raw.real(invalid.link.viewport.normalizedY);
        raw.integer(invalid.link.viewport.coordinateMask);
        raw.integer(std::uint8_t(1));
        raw.integer(std::uint32_t(0));
        Cache::Bytes compressed(::compressBound(raw.data().size()));
        uLongf length = compressed.size();
        CHECK(::compress2(compressed.data(), &length, raw.data().data(), raw.data().size(), 1) == Z_OK);
        compressed.resize(length);
        Cache::detail::Writer file(2048);
        for (const std::uint32_t field : { 0x45504133u,
                                           3u,
                                           1u,
                                           static_cast<std::uint32_t>(12 + length),
                                           2u,
                                           static_cast<std::uint32_t>(4 + length),
                                           static_cast<std::uint32_t>(raw.data().size()) })
            file.integer(field);
        file.raw(compressed);
        CHECK(Cache::writeAtomically(path, file.data()));
        CHECK(!epub::Cache::loadAt(path) && !fs::exists(path));
    }
    return true;
}

bool epubCacheUsesCanonicalPathAndSize()
{
    Directory directory;
    CHECK(!directory.path.empty());
    const auto source = directory.path / "source.epub";
    const auto alias = directory.path / "alias.epub";
    const auto renamed = directory.path / "renamed.epub";
    ::paperbox::model::DocumentSettings settings;
    const auto cachePath = [&](const fs::path& path) {
        return epub::Cache::cacheFilePath(directory.path, path, settings);
    };

    CHECK(Cache::writeAtomically(source, Cache::Bytes(3, 'a')));
    const auto original = cachePath(source);
    CHECK(!original.empty() && original.stem().string().size() == 64);
    fs::create_symlink(source, alias);
    CHECK(cachePath(alias) == original);
    for (const auto size : { 0u, 3u, 4u }) {
        CHECK(Cache::writeAtomically(source, Cache::Bytes(size, 'b')));
        CHECK(!cachePath(source).empty());
        CHECK((cachePath(source) == original) == (size == 3));
    }
    CHECK(Cache::writeAtomically(source, Cache::Bytes(3, 'b')));
    fs::rename(source, renamed);
    CHECK(!cachePath(renamed).empty() && cachePath(renamed) != original);
    for (const auto& invalid : { fs::path { }, source, alias, directory.path })
        CHECK(cachePath(invalid).empty());
    return true;
}

bool validatesPdfOutlines()
{
    Directory directory;
    CHECK(!directory.path.empty());
    const auto sourcePath = directory.path / "source.pdf";
    CHECK(Cache::writeAtomically(sourcePath, Cache::Bytes { 1, 2, 3 }));
    auto source = ::paperbox::InputFile::open(sourcePath);
    CHECK(source && ::lseek(source->descriptor(), 2, SEEK_SET) == 2);
    const auto path = pdf::tocCachePath(directory.path, source->descriptor());
    CHECK(!path.empty() && ::lseek(source->descriptor(), 0, SEEK_CUR) == 2);
    CHECK(pdf::tocCachePath({ }, source->descriptor()).empty());
    CHECK(pdf::saveToc(path, 2, { node() }));
    CHECK(pdf::loadToc(path, 2)->front().title == node().title);
    CHECK(!pdf::loadToc(path, 1) && !fs::exists(path));
    for (int field = 0; field < 6; ++field) {
        auto invalid = node();
        switch (field) {
        case 0:
            invalid.link.external = true;
            break;
        case 1:
            invalid.link.valid = false;
            break;
        case 2:
            invalid.link.viewport.page = -1;
            break;
        case 3:
            invalid.link.viewport.normalizedY = std::numeric_limits<double>::quiet_NaN();
            break;
        case 4:
            invalid.link.viewport.normalizedX = 1.1;
            break;
        case 5:
            invalid.link.viewport.coordinateMask = 0;
            break;
        }
        CHECK(!pdf::saveToc(path, 2, { invalid }));
    }
    CHECK(pdf::saveToc(path, 2, { }));
    auto empty = pdf::loadToc(path, 2);
    CHECK(empty && empty->empty());
    for (const int depth : { 7, 8, 9 }) {
        auto outline = node();
        for (int level = 0; level < depth; ++level) {
            auto parent = node();
            parent.children.push_back(std::move(outline));
            outline = std::move(parent);
        }
        CHECK(pdf::saveToc(path, 2, { outline }) == (depth < 8));
        CHECK(pdf::loadToc(path, 2));
    }
    CHECK(epub::Cache::saveAcceleratorAt(path, Cache::Bytes { 1 }));
    CHECK(!pdf::loadToc(path, 2) && !fs::exists(path));
    CHECK(Cache::writeAtomically(sourcePath, Cache::Bytes { 4, 5, 6 }));
    auto replaced = ::paperbox::InputFile::open(sourcePath);
    CHECK(replaced && pdf::tocCachePath(directory.path, replaced->descriptor()) != path);
    return true;
}

bool boundsStorageAndSkipsSpecialFiles()
{
    Directory directory;
    CHECK(!directory.path.empty());
    const auto path = directory.path / "data.bin";
    CHECK(Cache::writeAtomically(path, Cache::Bytes { 0, 1, 2, 3 }));
    CHECK(!Cache::readBounded(path, 3));
    CHECK(Cache::readBounded(path, 4)->size() == 4);
    const auto link = directory.path / "link.bin";
    fs::create_symlink(path, link);
    CHECK(!Cache::readBounded(link, 100));
    const auto fifo = directory.path / "fifo.bin";
    CHECK(::mkfifo(fifo.c_str(), 0600) == 0);
    CHECK(!Cache::readBounded(fifo, 100));
    CHECK(!Cache::writeAtomically({ }, { }));
    CHECK(!epub::Cache::saveOutlineAt({ }, { }));
    CHECK(!pdf::saveToc({ }, 0, { }));
    CHECK(!Cache::writeAtomically(directory.path, Cache::Bytes { 9 }));
    CHECK(Cache::readBounded(path, 4)->size() == 4);
    return true;
}

bool measuresAndCleansCacheTrees()
{
    Directory directory;
    CHECK(!directory.path.empty());
    using namespace std::chrono;
    const auto root = directory.path / "root";
    const auto cutoff = floor<seconds>(system_clock::now()) - days(90);

    struct Entry {
        const char* path;
        std::size_t size;
        seconds offset;
        bool pruned;
        bool cleared;
    };

    const Entry entries[] {
        { "ocr/hash/nested/old.bin", 1, seconds(-1), true, true },
        { "ocr/at-cutoff.bin", 2, seconds(0), true, true },
        { "ocr/new.bin", 3, seconds(1), false, true },
        { "ocr/.paperbox-worker-active", 4, seconds(1), false, false },
        { "epub_accel/current.bin", 5, days(91), false, false },
        { "pdf_toc/old.bin", 6, days(-1), true, true },
        { "unrelated/old.bin", 7, days(-1), false, false },
        { "../outside/file.bin", 8, days(-1), false, false },
    };
    for (const auto& entry : entries) {
        const auto path = root / entry.path;
        CHECK(Cache::writeAtomically(path, Cache::Bytes(entry.size)));
        fs::last_write_time(path, fs::file_time_type::clock::from_sys(cutoff + entry.offset));
    }
    fs::create_directory_symlink(directory.path / "outside", root / "ocr" / "dir-link");
    fs::create_symlink(directory.path / "outside" / "file.bin", root / "ocr" / "file-link");
    fs::create_directory_symlink(root, directory.path / "root-link");
    CHECK(::mkfifo((root / "ocr" / "pipe").c_str(), 0600) == 0);

    const auto usage = paperbox::measureCacheUsage(root);
    CHECK(usage.errors == 0 && usage.ocrBytes == 6 && usage.epubAcceleratorBytes == 5 && usage.pdfTocBytes == 6);
    for (const auto& disabled : { fs::path { }, root / "missing", directory.path / "root-link" / "" }) {
        const auto unused = paperbox::measureCacheUsage(disabled);
        CHECK(unused.totalBytes() == 0 && unused.errors == 0);
        CHECK(paperbox::clearCaches(disabled, paperbox::CacheKind::All).filesRemoved == 0);
    }

    const auto pruned = paperbox::pruneCaches(root, cutoff);
    CHECK(pruned.errors == 0 && pruned.filesRemoved == 3 && pruned.dirsRemoved == 2);
    for (const auto& entry : entries)
        CHECK(fs::exists(root / entry.path) == !entry.pruned);
    CHECK(fs::is_directory(root / "pdf_toc") && fs::is_directory(root / "ocr"));

    const auto cleared = paperbox::clearCaches(root, paperbox::CacheKind::Ocr);
    CHECK(cleared.errors == 0 && cleared.filesRemoved == 1 && cleared.dirsRemoved == 0);
    for (const auto& entry : entries)
        CHECK(fs::exists(root / entry.path) == !entry.cleared);
    CHECK(fs::is_symlink(root / "ocr" / "dir-link") && fs::is_symlink(root / "ocr" / "file-link"));
    CHECK(fs::is_fifo(root / "ocr" / "pipe"));

    fs::create_directory_symlink(directory.path / "outside", root / "symlink-tree");
    fs::rename(root / "pdf_toc", root / "empty-toc");
    fs::rename(root / "symlink-tree", root / "pdf_toc");
    CHECK(paperbox::clearCaches(root, paperbox::CacheKind::PdfToc).filesRemoved == 0);
    CHECK(fs::exists(directory.path / "outside" / "file.bin"));
    return true;
}

bool reportsInaccessibleCacheDirectories()
{
    if (::geteuid() == 0)
        return true;
    Directory directory;
    CHECK(!directory.path.empty());
    const auto root = directory.path;
    fs::create_directories(root / "ocr" / "nested");
    for (const auto& restricted : { root, root / "ocr", root / "ocr" / "nested" }) {
        for (const auto permissions : { 0400, 0100 }) {
            CHECK(::chmod(restricted.c_str(), permissions) == 0);
            const auto usage = paperbox::measureCacheUsage(root);
            const auto cleanup = paperbox::clearCaches(root, paperbox::CacheKind::Ocr);
            CHECK(::chmod(restricted.c_str(), 0700) == 0);
            CHECK(usage.errors == 1 && usage.totalBytes() == 0);
            CHECK(cleanup.errors == 1 && cleanup.filesRemoved == 0 && cleanup.dirsRemoved == 0);
        }
    }
    return true;
}

} // namespace

int main()
{
    return pdfFileFingerprints() && epubLayoutDigest() && identitiesAndSections() && rejectsCorruptContainers()
            && validatesPdfOutlines() && boundsStorageAndSkipsSpecialFiles() && validatesEpubOutlineRecords()
            && epubCacheUsesCanonicalPathAndSize() && measuresAndCleansCacheTrees()
            && reportsInaccessibleCacheDirectories()
        ? 0
        : 1;
}
