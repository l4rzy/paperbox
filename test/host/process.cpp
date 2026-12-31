// SPDX-FileCopyrightText: 2026 l4rzy <me@23ro.org>
// SPDX-License-Identifier: GPL-3.0-or-later
#include "host/runtime/process.hpp"
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string_view>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <sys/wait.h>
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

bool launcherFailurePaths()
{
    using ::paperbox::host::WorkerProcess;
    char pattern[] = "/tmp/paperbox-bwrap-test-XXXXXX";
    CHECK(::mkdtemp(pattern));
    const std::filesystem::path directory(pattern);

    struct Cleanup {
        std::filesystem::path path;

        ~Cleanup()
        {
            std::error_code error;
            std::filesystem::remove_all(path, error);
        }
    } cleanup { directory };

    WorkerProcess process;
    std::string error;
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(2);
    CHECK(process.startBubblewrap("/nonexistent/bubblewrap", "/proc/self/exe", { }, directory, { }, deadline, &error)
          == -1);
    CHECK(error.find("Bubblewrap executable is unavailable") != std::string::npos);

    const auto failedLauncher = directory / "fake-bwrap-fail";
    {
        FILE* script = std::fopen(failedLauncher.c_str(), "wb");
        CHECK(script);
        const char body[] = "#!/bin/sh\nexit 1\n";
        CHECK(std::fwrite(body, 1, sizeof(body) - 1, script) == sizeof(body) - 1);
        CHECK(std::fclose(script) == 0);
    }
    CHECK(::chmod(failedLauncher.c_str(), 0700) == 0);

    // A launcher that exits without writing the status object is bounded by
    // the caller's deadline and reaped rather than left as a zombie.
    error.clear();
    CHECK(process.startBubblewrap(failedLauncher,
                                  "/proc/self/exe",
                                  { },
                                  directory,
                                  { },
                                  std::chrono::steady_clock::now() + std::chrono::seconds(2),
                                  &error)
          == -1);
    CHECK(error.find("did not report") != std::string::npos);

    // A compliant launcher writes its child PID JSON object to fd 3. Use a
    // small script so this path is deterministic without requiring bwrap.
    const auto launcher = directory / "fake-bwrap";
    {
        FILE* script = std::fopen(launcher.c_str(), "wb");
        CHECK(script);
        const char body[] = "#!/bin/sh\nprintf '{\"child-pid\": 1234}' >&3\nexec sleep 5\n";
        CHECK(std::fwrite(body, 1, sizeof(body) - 1, script) == sizeof(body) - 1);
        CHECK(std::fclose(script) == 0);
    }
    CHECK(::chmod(launcher.c_str(), 0700) == 0);
    error.clear();
    const int reported = process.startBubblewrap(launcher,
                                                 "/proc/self/exe",
                                                 { "--socket", "socket" },
                                                 directory,
                                                 { directory },
                                                 std::chrono::steady_clock::now() + std::chrono::seconds(2),
                                                 &error);
    CHECK(reported == 1234);
    process.stop();

    error.clear();
    CHECK(!process.start("/nonexistent/paperbox-worker", { }, &error));
    CHECK(!error.empty());
    error.clear();
    CHECK(!process.start("/tmp", { }, &error));
    CHECK(!error.empty());
    return true;
}

bool removesStaleWorkerSessionsBeforeSpawn()
{
    using ::paperbox::host::WorkerProcess;
    const auto root = ::paperbox::host::temporaryDirectory();
    CHECK(!root.empty());

    const pid_t child = ::fork();
    CHECK(child >= 0);
    if (child == 0)
        ::_exit(0);
    int status = 0;
    CHECK(::waitpid(child, &status, 0) == child);
    const std::string deadPid = std::to_string(child);

    const auto staleDirectory = root / ("worker-" + deadPid + "-stale");
    const auto staleSocket = root / ("worker-" + deadPid + "-socket");
    const auto activeDirectory = root / ("worker-" + std::to_string(::getpid()) + "-active");
    const auto malformed = root / "worker-not-a-pid-dir";
    std::error_code ignored;
    std::filesystem::remove_all(staleDirectory, ignored);
    std::filesystem::remove(staleSocket, ignored);
    std::filesystem::remove_all(activeDirectory, ignored);
    std::filesystem::remove_all(malformed, ignored);
    std::filesystem::create_directories(staleDirectory);
    std::filesystem::create_directories(activeDirectory);
    std::filesystem::create_directories(malformed);
    for (const auto& name : { "ctrl.sock", "fd.sock" }) {
        FILE* file = std::fopen((staleDirectory / name).c_str(), "wb");
        CHECK(file);
        CHECK(std::fclose(file) == 0);
    }
    sockaddr_un address { };
    address.sun_family = AF_UNIX;
    const auto socketPath = staleSocket.string();
    CHECK(socketPath.size() < sizeof(address.sun_path));
    std::memcpy(address.sun_path, socketPath.c_str(), socketPath.size() + 1);
    const int socketFd = ::socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    CHECK(socketFd >= 0);
    const int bound = ::bind(socketFd, reinterpret_cast<const sockaddr*>(&address), sizeof(address));
    ::close(socketFd);
    CHECK(bound == 0);

    WorkerProcess process;
    std::string error;
    CHECK(process.start("/proc/self/exe", { "--probe" }, &error));
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(2);
    while (std::chrono::steady_clock::now() < deadline) {
        if (const auto exit = process.takeExit()) {
            CHECK(*exit == 7);
            break;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    CHECK(!process.takeExit());
    CHECK(!std::filesystem::exists(staleDirectory));
    CHECK(!std::filesystem::exists(staleSocket));
    CHECK(std::filesystem::exists(activeDirectory));
    CHECK(std::filesystem::exists(malformed));
    std::filesystem::remove_all(activeDirectory, ignored);
    std::filesystem::remove_all(malformed, ignored);
    return true;
}

bool handlesMissingPathAndInvalidNames()
{
    using ::paperbox::host::WorkerProcess;
    const char* oldPath = std::getenv("PATH");
    const std::optional<std::string> savedPath = oldPath ? std::optional<std::string>(oldPath) : std::nullopt;
    CHECK(::unsetenv("PATH") == 0);
    const bool missingPathResult = WorkerProcess::findExecutable("paperbox-worker").empty();
    const bool restoreResult = savedPath ? ::setenv("PATH", savedPath->c_str(), 1) == 0 : ::unsetenv("PATH") == 0;
    CHECK(missingPathResult && restoreResult);
    CHECK(WorkerProcess::findExecutable({ }).empty());
    CHECK(WorkerProcess::findExecutable(std::string_view("bad\0name", 8)).empty());
    return true;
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
    return temporaryDirectoryIsPrivate() && bubblewrapPidValidation() && launchValidation() && launcherFailurePaths()
            && removesStaleWorkerSessionsBeforeSpawn() && handlesMissingPathAndInvalidNames() && discoversWorkerOnPath()
            && discoversExecutableOnPath()
        ? 0
        : 1;
}
