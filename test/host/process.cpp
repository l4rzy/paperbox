// SPDX-FileCopyrightText: 2026 l4rzy <me@23ro.org>
// SPDX-License-Identifier: GPL-3.0-or-later
#include "host/runtime/process.hpp"
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <string_view>
#include <sys/stat.h>
#include <thread>
#include <unistd.h>

#define CHECK(condition)                                                                                               \
    do {                                                                                                               \
        if (!(condition)) {                                                                                            \
            std::fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #condition);                                       \
            return false;                                                                                              \
        }                                                                                                              \
    } while (false)

namespace {

bool temporaryDirectoryIsPrivate()
{
    const auto path = ::paperbox::host::temporaryDirectory();
    CHECK(path == std::filesystem::temp_directory_path() / ("paperbox-" + std::to_string(::getuid())));
    struct stat info { };
    CHECK(::lstat(path.c_str(), &info) == 0 && S_ISDIR(info.st_mode));
    CHECK(info.st_uid == ::geteuid() && (info.st_mode & 0777) == 0700);
    return true;
}

bool bubblewrapPidValidation()
{
    using ::paperbox::host::parseBubblewrapPid;

    struct Case {
        std::string_view status;
        std::optional<int> pid;
    };

    for (const auto& row : { Case { R"({ "child-pid": 123 })", 123 },
                             Case { "{\n  \"child-pid\": 456, \"mntns\": 789\n}\n", 456 },
                             Case { R"({ "child-pid": 0 })", { } },
                             Case { R"({ "child-pid": -1 })", { } },
                             Case { R"({ "child-pid": 2147483648 })", { } },
                             Case { R"({ "child-pid": 1.5 })", { } },
                             Case { R"({ "child-pid": "123" })", { } },
                             Case { R"({ "child-pid": 123)", { } },
                             Case { R"({ "pid": 123 })", { } },
                             Case { { }, { } } }) {
        CHECK(parseBubblewrapPid(row.status) == row.pid);
    }
    return true;
}

bool launchValidation()
{
    using ::paperbox::host::WorkerProcess;
    const auto binary = std::filesystem::path("/proc/self/exe");
    CHECK(WorkerProcess::findBinary(binary) == binary);
    const auto nulPath = std::filesystem::path(binary.string() + std::string("\0ignored", 8));
    for (const auto& invalid : { std::filesystem::path("/tmp"),
                                 std::filesystem::path("/proc/self/status"),
                                 std::filesystem::path("/proc/self/exe/missing"),
                                 nulPath })
        CHECK(WorkerProcess::findBinary(invalid).empty());

    struct Case {
        std::filesystem::path binary;
        std::vector<std::string> arguments;
    };

    for (const auto& row :
         { Case { { }, { } }, Case { nulPath, { } }, Case { binary, { std::string("--probe\0ignored", 15) } } }) {
        WorkerProcess process;
        std::string error;
        CHECK(!process.start(row.binary, row.arguments, &error));
        CHECK(!error.empty() && process.pid() == -1);
    }
    WorkerProcess process;
    std::string error;
    CHECK(process.start(binary, { "--probe" }, &error));
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(2);
    while (std::chrono::steady_clock::now() < deadline) {
        if (const auto exit = process.takeExit()) {
            CHECK(*exit == 7 && process.pid() == -1);
            CHECK(!process.takeExit());
            return true;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    CHECK(false);
}

bool discoversWorkerOnPath()
{
    using ::paperbox::host::WorkerProcess;
    char pattern[] = "/tmp/paperbox-worker-path-XXXXXX";
    CHECK(::mkdtemp(pattern));
    const std::filesystem::path directory(pattern);
    const auto worker = directory / "paperbox-worker";
    // Use the current process executable's path so the link works regardless of cwd.
    std::filesystem::create_symlink(std::filesystem::read_symlink("/proc/self/exe"), worker);
    const char* oldPath = std::getenv("PATH");
    const std::optional<std::string> savedPath = oldPath ? std::optional<std::string>(oldPath) : std::nullopt;
    const auto before = WorkerProcess::findBinary({ });
    const auto searchPath = (directory / "missing").string() + ':' + directory.string();
    const auto result = ::setenv("PATH", searchPath.c_str(), 1);
    const auto discovered = WorkerProcess::findBinary({ });
    const auto explicitMissing = WorkerProcess::findBinary(directory / "missing");
    if (savedPath)
        ::setenv("PATH", savedPath->c_str(), 1);
    else
        ::unsetenv("PATH");
    std::filesystem::remove(worker);
    std::filesystem::remove(directory);
    CHECK(result == 0 && explicitMissing.empty());
    // Configured builds may already have an executable and give it precedence.
    CHECK(discovered == worker || (!before.empty() && discovered == before));
    return true;
}

bool discoversExecutableOnPath()
{
    using ::paperbox::host::WorkerProcess;
    char pattern[] = "/tmp/paperbox-executable-path-XXXXXX";
    CHECK(::mkdtemp(pattern));
    const std::filesystem::path directory(pattern);
    const auto executable = directory / "sandbox-launcher";
    std::filesystem::create_symlink(std::filesystem::read_symlink("/proc/self/exe"), executable);
    const char* oldPath = std::getenv("PATH");
    const std::optional<std::string> savedPath = oldPath ? std::optional<std::string>(oldPath) : std::nullopt;
    const auto searchPath = (directory / "missing").string() + ':' + directory.string();
    const auto result = ::setenv("PATH", searchPath.c_str(), 1);
    const auto discovered = WorkerProcess::findExecutable("sandbox-launcher");
    const auto missing = WorkerProcess::findExecutable("missing-sandbox-launcher");
    const auto withSeparator = WorkerProcess::findExecutable("missing/sandbox-launcher");
    if (savedPath)
        ::setenv("PATH", savedPath->c_str(), 1);
    else
        ::unsetenv("PATH");
    std::filesystem::remove(executable);
    std::filesystem::remove(directory);
    CHECK(result == 0);
    CHECK(discovered == executable);
    CHECK(missing.empty() && withSeparator.empty());
    return true;
}

} // namespace

int main(int argc, char** argv)
{
    if (argc == 2 && std::string_view(argv[1]) == "--probe")
        return 7;
    return temporaryDirectoryIsPrivate() && bubblewrapPidValidation() && launchValidation() && discoversWorkerOnPath()
            && discoversExecutableOnPath()
        ? 0
        : 1;
}
