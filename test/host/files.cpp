// SPDX-FileCopyrightText: 2026 l4rzy <me@23ro.org>
// SPDX-License-Identifier: GPL-3.0-or-later

#include "host/io/output_file.hpp"

#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <string_view>
#include <sys/stat.h>
#include <utility>

#include <fcntl.h>
#include <unistd.h>

namespace {

enum class WriteFault { None, Partial, Interrupted, Failed, Zero };
WriteFault writeFault = WriteFault::None;
int writes = 0;
int syncFd = -1;
int syncInterrupts = 0;
bool syncFailure = false;
bool synced = false;
bool renamedBeforeSync = false;

} // namespace

extern "C" ssize_t __real_write(int, const void*, std::size_t);
extern "C" int __real_fsync(int);
extern "C" int __real_rename(const char*, const char*);

// Faults apply only while the test invokes the native staging/commit operation.
extern "C" ssize_t __wrap_write(int fd, const void* data, std::size_t count)
{
    const int attempt = writes++;
    if (writeFault == WriteFault::Interrupted && attempt == 0) {
        errno = EINTR;
        return -1;
    }
    if (writeFault == WriteFault::Failed && attempt > 0) {
        errno = EIO;
        return -1;
    }
    if (writeFault == WriteFault::Zero)
        return 0;
    if (writeFault != WriteFault::None)
        count = std::min(count, std::size_t(3));
    return __real_write(fd, data, count);
}

extern "C" int __wrap_fsync(int fd)
{
    if (fd == syncFd) {
        if (syncInterrupts > 0) {
            --syncInterrupts;
            errno = EINTR;
            return -1;
        }
        if (syncFailure) {
            errno = EIO;
            return -1;
        }
    }
    const int result = __real_fsync(fd);
    if (fd == syncFd && result == 0)
        synced = true;
    return result;
}

extern "C" int __wrap_rename(const char* source, const char* target)
{
    if (syncFd >= 0 && !synced)
        renamedBeforeSync = true;
    return __real_rename(source, target);
}

#define CHECK(condition)                                                                                               \
    do {                                                                                                               \
        if (!(condition)) {                                                                                            \
            std::fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #condition);                                       \
            return false;                                                                                              \
        }                                                                                                              \
    } while (false)

namespace {

using namespace paperbox;
namespace fs = std::filesystem;

struct Directory {
    fs::path path;

    Directory()
    {
        char pattern[] = "/tmp/paperbox-files-XXXXXX";
        if (const char* directory = ::mkdtemp(pattern))
            path = directory;
    }

    ~Directory()
    {
        std::error_code error;
        if (!path.empty())
            fs::remove_all(path, error);
    }
};

void writePath(const fs::path& path, std::string_view text)
{
    std::ofstream file(path, std::ios::binary);
    file << text;
}

std::string readPath(const fs::path& path)
{
    std::ifstream file(path, std::ios::binary);
    return { std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>() };
}

std::size_t descriptorCount()
{
    return static_cast<std::size_t>(std::distance(fs::directory_iterator("/proc/self/fd"), fs::directory_iterator()));
}

bool retainedSourcesHaveIndependentOffsets()
{
    for (const bool replace : { false, true }) {
        Directory directory;
        CHECK(!directory.path.empty());
        const auto path = directory.path / "source.pdf";
        writePath(path, "original");
        auto source = ::paperbox::InputFile::open(path);
        CHECK(source);
        CHECK((::fcntl(source->descriptor(), F_GETFD) & FD_CLOEXEC) != 0);
        CHECK(::lseek(source->descriptor(), 4, SEEK_SET) == 4);
        if (replace) {
            const auto replacement = directory.path / "replacement.pdf";
            writePath(replacement, "replacement");
            fs::rename(replacement, path);
        } else {
            fs::remove(path);
        }
        auto first = source->openReader();
        auto second = source->openReader();
        CHECK(first && second);
        CHECK((::fcntl(first.get(), F_GETFL) & O_ACCMODE) == O_RDONLY);
        CHECK((::fcntl(first.get(), F_GETFD) & FD_CLOEXEC) != 0);
        char bytes[8];
        CHECK(::read(first.get(), bytes, sizeof(bytes)) == 8 && std::string_view(bytes, 8) == "original");
        CHECK(::lseek(second.get(), 0, SEEK_CUR) == 0);
        CHECK(::lseek(source->descriptor(), 0, SEEK_CUR) == 4);
        const int retained = source->descriptor();
        source.reset();
        CHECK(::fcntl(retained, F_GETFD) == -1 && errno == EBADF);
        CHECK(::read(second.get(), bytes, sizeof(bytes)) == 8 && std::string_view(bytes, 8) == "original");
    }
    return true;
}

bool stagedInputsHandleWriteFailures()
{
    for (const auto fault :
         { WriteFault::None, WriteFault::Partial, WriteFault::Interrupted, WriteFault::Failed, WriteFault::Zero }) {
        Directory directory;
        CHECK(!directory.path.empty());
        constexpr std::string_view text = "staged document bytes";
        writes = 0;
        writeFault = fault;
        std::string error;
        auto input = ::paperbox::InputFile::stage(std::as_bytes(std::span(text)), directory.path, &error);
        writeFault = WriteFault::None;
        const bool successful = fault != WriteFault::Failed && fault != WriteFault::Zero;
        CHECK(bool(input) == successful);
        if (input) {
            const auto stagedPath = input->path();
            CHECK(readPath(stagedPath) == text);
            CHECK((::fcntl(input->descriptor(), F_GETFL) & O_ACCMODE) == O_RDONLY);
            CHECK(::lseek(input->descriptor(), 0, SEEK_CUR) == 0);
            struct stat info { };
            CHECK(::fstat(input->descriptor(), &info) == 0 && (info.st_mode & 0777) == 0600);
            auto reader = input->openReader();
            CHECK(reader);
            ::paperbox::InputFile moved = std::move(*input);
            CHECK(input->descriptor() == -1);
            input.reset();
            CHECK(fs::exists(stagedPath));
        } else {
            CHECK(!error.empty());
        }
        CHECK(fs::is_empty(directory.path));
    }
    Directory directory;
    CHECK(!directory.path.empty());
    auto empty = ::paperbox::InputFile::stage({ }, directory.path);
    CHECK(empty && fs::file_size(empty->path()) == 0);
    return true;
}

bool outputsPublishOnlyAfterSuccess()
{
    enum class Outcome { Success, Abandoned, SyncFailure, RenameFailure };
    for (const auto outcome : { Outcome::Success, Outcome::Abandoned, Outcome::SyncFailure, Outcome::RenameFailure }) {
        Directory directory;
        CHECK(!directory.path.empty());
        const auto target = directory.path / "output.pdf";
        if (outcome == Outcome::RenameFailure) {
            fs::create_directory(target);
            writePath(target / "keep", "original");
        } else {
            writePath(target, "original");
        }
        fs::path staged;
        int descriptor = -1;
        {
            auto output = ::paperbox::host::OutputFile::create(target);
            CHECK(output);
            staged = output->stagedPath();
            descriptor = output->descriptor();
            CHECK(staged.parent_path() == target.parent_path());
            CHECK((::fcntl(descriptor, F_GETFD) & FD_CLOEXEC) != 0);
            CHECK(output->write(std::as_bytes(std::span("new PDF", std::size_t(7)))));
            CHECK(readPath(outcome == Outcome::RenameFailure ? target / "keep" : target) == "original");
            if (outcome != Outcome::Abandoned) {
                syncFd = descriptor;
                synced = renamedBeforeSync = false;
                syncFailure = outcome == Outcome::SyncFailure;
                syncInterrupts = 1;
                std::string error;
                const bool committed = output->commit(&error);
                syncFd = -1;
                syncFailure = false;
                CHECK(committed == (outcome == Outcome::Success));
                CHECK(!renamedBeforeSync);
                CHECK(error.empty() == committed);
                CHECK(!committed || (synced && !fs::exists(staged) && !output->commit()));
            }
        }
        CHECK(!fs::exists(staged));
        CHECK(::fcntl(descriptor, F_GETFD) == -1 && errno == EBADF);
        CHECK(readPath(outcome == Outcome::RenameFailure ? target / "keep" : target)
              == (outcome == Outcome::Success ? "new PDF" : "original"));
    }
    return true;
}

bool movesAndFailuresDoNotLeak()
{
    Directory directory;
    CHECK(!directory.path.empty());
    const auto before = descriptorCount();
    for (int attempt = 0; attempt < 64; ++attempt) {
        auto first = ::paperbox::InputFile::stage({ }, directory.path);
        auto second = ::paperbox::InputFile::stage({ }, directory.path);
        CHECK(first && second);
        const auto removed = first->path();
        *first = std::move(*second);
        CHECK(!fs::exists(removed));
        auto output = ::paperbox::host::OutputFile::create(directory.path / "output.pdf");
        auto other = ::paperbox::host::OutputFile::create(directory.path / "other.pdf");
        CHECK(output && other);
        const auto discarded = output->stagedPath();
        *output = std::move(*other);
        CHECK(!fs::exists(discarded));
        CHECK(!::paperbox::InputFile::open(directory.path / "missing.pdf"));
        CHECK(!::paperbox::InputFile::stage({ }, directory.path / "missing"));
        CHECK(!::paperbox::host::OutputFile::create(directory.path / "missing" / "output.pdf"));
    }
    CHECK(fs::is_empty(directory.path) && descriptorCount() == before);
    CHECK(!::paperbox::InputFile::open(fs::path(std::string("bad\0path", 8))));
    CHECK(!::paperbox::host::OutputFile::create({ }));
    CHECK(!::paperbox::InputFile::stage({ }, { }));
    return true;
}

bool inputsRejectSpecialFiles()
{
    Directory directory;
    CHECK(!directory.path.empty());
    const auto regular = directory.path / "document.pdf";
    const auto link = directory.path / "link.pdf";
    const auto fifo = directory.path / "fifo.pdf";
    writePath(regular, "document");
    fs::create_symlink(regular, link);
    CHECK(::mkfifo(fifo.c_str(), 0600) == 0);

    struct Case {
        fs::path path;
        bool accepted;
    };

    for (const auto& row : { Case { regular, true },
                             Case { link, true },
                             Case { fifo, false },
                             Case { directory.path, false },
                             Case { "/dev/null", false } }) {
        std::string error;
        auto input = ::paperbox::InputFile::open(row.path, &error);
        CHECK(bool(input) == row.accepted);
        CHECK(error.empty() == row.accepted);
    }
    return true;
}

} // namespace

int main()
{
    return retainedSourcesHaveIndependentOffsets() && stagedInputsHandleWriteFailures()
            && outputsPublishOnlyAfterSuccess() && movesAndFailuresDoNotLeak() && inputsRejectSpecialFiles()
        ? 0
        : 1;
}
