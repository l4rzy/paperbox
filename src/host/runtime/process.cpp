// SPDX-FileCopyrightText: 2026 l4rzy <me@23ro.org>
// SPDX-License-Identifier: GPL-3.0-or-later
#include "host/runtime/process.hpp"
#include <paperbox/file_descriptor.hpp>

#include <algorithm>
#include <array>
#include <cerrno>
#include <charconv>
#include <chrono>
#include <csignal>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <spawn.h>
#include <string_view>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <thread>
#include <unistd.h>

extern char** environ;

namespace paperbox::host {
namespace {

bool isExecutable(const std::filesystem::path& path)
{
    std::error_code error;
    return !path.empty() && std::filesystem::is_regular_file(path, error) && ::access(path.c_str(), X_OK) == 0;
}

std::filesystem::path absolutePath(const std::filesystem::path& path)
{
    std::error_code error;
    const auto result = std::filesystem::absolute(path, error);
    return error ? std::filesystem::path { } : result;
}

void removeOrphans(const std::filesystem::path& root)
{
    std::error_code error;
    for (std::filesystem::directory_iterator it(root, error), end; !error && it != end; it.increment(error)) {
        const auto name = it->path().filename().string();
        if (!name.starts_with("worker-"))
            continue;
        const auto dash = name.find('-', 7);
        if (dash == std::string::npos)
            continue;
        int pid = 0;
        const auto result = std::from_chars(name.data() + 7, name.data() + dash, pid);
        if (result.ec != std::errc { } || result.ptr != name.data() + dash || pid <= 0 || ::kill(pid, 0) == 0
            || errno != ESRCH)
            continue;
        const auto status = it->symlink_status(error);
        if (error)
            break;
        if (std::filesystem::is_socket(status))
            ::unlink(it->path().c_str());
        if (std::filesystem::is_directory(status)) {
            // Remove only our known socket files; never recursively delete content.
            ::unlink((it->path() / "ctrl.sock").c_str());
            ::unlink((it->path() / "fd.sock").c_str());
            ::rmdir(it->path().c_str());
        }
    }
}

} // namespace

std::optional<int> parseBubblewrapPid(std::string_view status)
{
    constexpr std::string_view whitespace = " \r\n\t";
    const auto trimStart = [&] {
        status.remove_prefix(std::min(status.find_first_not_of(whitespace), status.size()));
    };
    trimStart();
    if (!status.starts_with('{') || status[status.find_last_not_of(whitespace)] != '}')
        return std::nullopt;
    status.remove_prefix(1);
    trimStart();
    constexpr std::string_view key = "\"child-pid\"";
    if (!status.starts_with(key))
        return std::nullopt;
    status.remove_prefix(key.size());
    trimStart();
    if (!status.starts_with(':'))
        return std::nullopt;
    status.remove_prefix(1);
    trimStart();
    int pid = 0;
    const auto result = std::from_chars(status.data(), status.data() + status.size(), pid);
    if (result.ec != std::errc { } || pid <= 0)
        return std::nullopt;
    status.remove_prefix(static_cast<std::size_t>(result.ptr - status.data()));
    trimStart();
    return status.starts_with('}') || status.starts_with(',') ? std::optional(pid) : std::nullopt;
}

std::filesystem::path temporaryDirectory()
{
    std::error_code error;
    const auto base = std::filesystem::temp_directory_path(error);
    if (error)
        return { };
    const auto root = base / ("paperbox-" + std::to_string(::getuid()));
    if (::mkdir(root.c_str(), 0700) != 0 && errno != EEXIST)
        return { };
    ::paperbox::FileDescriptor directory(::open(root.c_str(), O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC));
    struct stat info { };
    if (!directory || ::fstat(directory.get(), &info) != 0 || info.st_uid != ::geteuid()
        || ::fchmod(directory.get(), 0700) != 0)
        return { };
    return root;
}

WorkerProcess::~WorkerProcess()
{
    stop();
}

std::filesystem::path WorkerProcess::findBinary(const std::filesystem::path& hint)
{
    if (hint.native().find('\0') != std::string::npos)
        return { };
    // An explicit path is authoritative; only an empty hint enables discovery.
    if (!hint.empty())
        return isExecutable(hint) ? absolutePath(hint) : std::filesystem::path { };
#ifdef WORKER_BUILD_PATH
    if (isExecutable(WORKER_BUILD_PATH))
        return WORKER_BUILD_PATH;
#endif
#ifdef WORKER_INSTALL_PATH
    if (isExecutable(WORKER_INSTALL_PATH))
        return WORKER_INSTALL_PATH;
#endif
    return findExecutable("paperbox-worker");
}

std::filesystem::path WorkerProcess::findExecutable(std::string_view name)
{
    if (name.empty() || name.find('/') != std::string_view::npos || name.find('\0') != std::string_view::npos)
        return { };
    const char* environment = std::getenv("PATH");
    if (!environment)
        return { };
    std::string_view paths(environment);
    while (!paths.empty()) {
        const auto end = paths.find(':');
        const auto directory = paths.substr(0, end);
        if (!directory.empty()) {
            const std::filesystem::path candidate = std::filesystem::path(directory) / name;
            if (isExecutable(candidate))
                return absolutePath(candidate);
        }
        if (end == std::string_view::npos)
            break;
        paths.remove_prefix(end + 1);
    }
    return { };
}

bool WorkerProcess::start(const std::filesystem::path& binary,
                          const std::vector<std::string>& arguments,
                          std::string* error)
{
    return spawn(binary, arguments, error, -1);
}

bool WorkerProcess::spawn(const std::filesystem::path& binary,
                          const std::vector<std::string>& arguments,
                          std::string* error,
                          int infoFd)
{
    stop();
    if (binary.empty() || binary.native().find('\0') != std::string::npos
        || std::any_of(arguments.begin(), arguments.end(), [](const std::string& value) {
               return value.find('\0') != std::string::npos;
           })) {
        if (error)
            *error = "empty worker path or embedded NUL in launch arguments";
        return false;
    }
    auto root = temporaryDirectory();
    if (!root.empty())
        removeOrphans(root);
    std::vector<std::string> owned { binary.string() };
    owned.insert(owned.end(), arguments.begin(), arguments.end());
    std::vector<char*> argv;
    for (auto& value : owned)
        argv.push_back(value.data());
    argv.push_back(nullptr);
    posix_spawn_file_actions_t actions;
    int result = ::posix_spawn_file_actions_init(&actions);
    if (result != 0) {
        if (error)
            *error = std::strerror(result);
        return false;
    }
    // Applied inside libc's spawn implementation; no application code runs after fork.
    if (infoFd >= 0)
        result = ::posix_spawn_file_actions_adddup2(&actions, infoFd, 3);
    if (result == 0)
        result = ::posix_spawn_file_actions_addclosefrom_np(&actions, infoFd >= 0 ? 4 : 3);
    pid_t pid = -1;
    if (result == 0)
        result = ::posix_spawn(&pid, binary.c_str(), &actions, nullptr, argv.data(), environ);
    ::posix_spawn_file_actions_destroy(&actions);
    if (result != 0) {
        if (error)
            *error = std::strerror(result);
        return false;
    }
    m_pid = pid;
    return true;
}

int WorkerProcess::startBubblewrap(const std::filesystem::path& launcher,
                                   const std::filesystem::path& worker,
                                   std::vector<std::string> arguments,
                                   const std::filesystem::path& socketDirectory,
                                   const std::vector<std::filesystem::path>& tessDataDirectories,
                                   std::chrono::steady_clock::time_point deadline,
                                   std::string* error)
{
    using ::paperbox::FileDescriptor;
    const auto executable = findBinary(launcher);
    if (executable.empty()) {
        *error = "Bubblewrap executable is unavailable";
        return -1;
    }
    FileDescriptor info(::memfd_create("paperbox-bwrap-info", MFD_CLOEXEC));
    if (!info) {
        *error = std::strerror(errno);
        return -1;
    }

    // Keep the PID namespace shared so SO_PEERCRED authenticates both IPC peers.
    std::vector<std::string> command { "--unshare-user",
                                       "--unshare-net",
                                       "--unshare-ipc",
                                       "--unshare-uts",
                                       "--die-with-parent",
                                       "--new-session",
                                       "--cap-drop",
                                       "ALL",
                                       "--clearenv",
                                       "--setenv",
                                       "PATH",
                                       "/usr/bin",
                                       "--setenv",
                                       "LANG",
                                       "C.UTF-8",
                                       "--setenv",
                                       "HOME",
                                       "/nonexistent",
                                       "--setenv",
                                       "TMPDIR",
                                       "/tmp",
                                       "--proc",
                                       "/proc",
                                       "--dev",
                                       "/dev",
                                       "--tmpfs",
                                       "/tmp",
                                       "--chdir",
                                       "/",
                                       "--info-fd",
                                       "3" };
    std::vector<std::filesystem::path> paths { "/usr", "/lib", "/lib64", "/etc/ld.so.cache" };
#ifdef PAPERBOX_TESSDATA_DIR
    paths.emplace_back(PAPERBOX_TESSDATA_DIR);
    paths.emplace_back(PAPERBOX_SIGNATURE_FONT_DIR);
#endif
    paths.insert(paths.end(), tessDataDirectories.begin(), tessDataDirectories.end());
    for (const auto& path : paths) {
        std::error_code ec;
        if (!path.is_absolute() || !std::filesystem::exists(path, ec))
            continue;
        command.insert(command.end(), { "--ro-bind", path.string(), path.string() });
    }
    command.insert(command.end(),
                   { "--ro-bind",
                     worker.string(),
                     worker.string(),
                     "--bind",
                     socketDirectory.string(),
                     socketDirectory.string(),
                     "--",
                     worker.string() });
    command.insert(command.end(), arguments.begin(), arguments.end());
    command.insert(command.end(), { "--parent-pid", std::to_string(::getpid()), "--bwrap" });
    if (!spawn(executable, command, error, info.get()))
        return -1;

    // Bubblewrap writes its generated status object before the worker connects.
    std::array<char, 4096> status { };
    while (std::chrono::steady_clock::now() < deadline && !takeExit()) {
        const auto size = ::pread(info.get(), status.data(), status.size(), 0);
        if (size > 0) {
            if (const auto pid = parseBubblewrapPid({ status.data(), static_cast<std::size_t>(size) }))
                return *pid;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    *error = "Bubblewrap did not report a worker PID";
    return -1;
}

std::optional<int> WorkerProcess::takeExit()
{
    if (m_pid < 0)
        return std::nullopt;
    int status = 0;
    pid_t result;
    do {
        result = ::waitpid(m_pid, &status, WNOHANG);
    } while (result < 0 && errno == EINTR);
    if (result == 0)
        return std::nullopt;
    if (result < 0 && errno != ECHILD)
        return std::nullopt;
    m_pid = -1;
    if (result < 0)
        return -1;
    if (WIFEXITED(status))
        return WEXITSTATUS(status);
    if (WIFSIGNALED(status))
        return 128 + WTERMSIG(status);
    return -1;
}

void WorkerProcess::stop()
{
    if (m_pid < 0 || takeExit())
        return;
    ::kill(m_pid, SIGTERM);
    const auto until = std::chrono::steady_clock::now() + std::chrono::seconds(3);
    while (std::chrono::steady_clock::now() < until) {
        if (takeExit())
            return;
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    ::kill(m_pid, SIGKILL);
    const auto killedUntil = std::chrono::steady_clock::now() + std::chrono::seconds(1);
    while (std::chrono::steady_clock::now() < killedUntil) {
        if (takeExit())
            return;
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    // A child stuck in uninterruptible kernel I/O must not block the caller.
    // Its PID remains reserved until this independent reaper collects it.
    std::thread([pid = m_pid] {
        int status;
        while (::waitpid(pid, &status, 0) < 0 && errno == EINTR) { }
    }).detach();
    m_pid = -1;
}

} // namespace paperbox::host
