// SPDX-FileCopyrightText: 2026 l4rzy <me@23ro.org>
// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef PAPERBOX_HOST_RUNTIME_PROCESS_HPP
#define PAPERBOX_HOST_RUNTIME_PROCESS_HPP

#include <chrono>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace paperbox::host {

std::filesystem::path temporaryDirectory();
std::optional<int> parseBubblewrapPid(std::string_view status);

/// I/O-thread owned child. posix_spawn closes inherited descriptors above stderr.
class WorkerProcess {
public:
    ~WorkerProcess();
    WorkerProcess() = default;
    WorkerProcess(const WorkerProcess&) = delete;
    WorkerProcess& operator=(const WorkerProcess&) = delete;
    bool start(const std::filesystem::path& binary, const std::vector<std::string>& arguments, std::string* error);
    int startBubblewrap(const std::filesystem::path& launcher,
                        const std::filesystem::path& worker,
                        std::vector<std::string> arguments,
                        const std::filesystem::path& socketDirectory,
                        const std::vector<std::filesystem::path>& tessDataDirectories,
                        std::chrono::steady_clock::time_point deadline,
                        std::string* error);
    void stop();
    /// Reaps an exited process; nullopt means still running or already reaped.
    std::optional<int> takeExit();

    int pid() const noexcept { return m_pid; }

    static std::filesystem::path findBinary(const std::filesystem::path& hint);
    /// Resolves an executable name through PATH. Names containing a path separator are rejected.
    static std::filesystem::path findExecutable(std::string_view name);

private:
    bool spawn(const std::filesystem::path& binary,
               const std::vector<std::string>& arguments,
               std::string* error,
               int infoFd);

    int m_pid = -1;
};

} // namespace paperbox::host
#endif
