// SPDX-FileCopyrightText: 2026 l4rzy <me@23ro.org>
// SPDX-License-Identifier: GPL-3.0-or-later

#include <algorithm>
#include <cstdio>
#include <exception>
#include <filesystem>
#include <iostream>
#include <string>
#include <string_view>
#include <unistd.h>
#include <utility>
#include <vector>

#include <cxxopts/cxxopts.hpp>
#include <mupdf/fitz/version.h>

#include "internal/logging/logging.hpp"
#include "internal/model/sandbox_status.hpp"
#include "internal/protocol/compat.hpp"
#include "internal/transport/fd_channel.hpp"
#include "runtime/worker_server.hpp"
#include "sys/sandbox.hpp"
#ifdef PAPERBOX_HAVE_DJVU
#include <libdjvu/ddjvuapi.h>
#endif

namespace {

constexpr std::string_view DefaultTessDataDirectory = TESSDATA_DIR;
constexpr std::string_view SignatureFontDirectory = SIGNATURE_FONT_DIR;
constexpr unsigned char JsonControlCharLimit = 0x20;

// =============================================================================
// Worker Paths & Command-Line Options
// =============================================================================

std::string makeAbsolutePath(std::string_view path)
{
    if (path.empty())
        return {};
    std::error_code error;
    const auto absolutePath = std::filesystem::absolute(std::filesystem::path(path), error);
    return error ? std::string(path) : absolutePath.lexically_normal().string();
}

void appendUniquePath(std::vector<std::string>& paths, std::string path)
{
    if (!path.empty() && std::find(paths.begin(), paths.end(), path) == paths.end())
        paths.push_back(std::move(path));
}

cxxopts::Options makeWorkerOptions()
{
    cxxopts::Options options("paperbox-worker", "Sandboxed MuPDF worker for Paperbox.");
    options.add_options()("socket", "control Unix-domain socket for private plugin IPC", cxxopts::value<std::string>(),
                          "PATH")("fd-socket", "Unix-domain socket for private descriptor transfer",
                                  cxxopts::value<std::string>(), "PATH")(
        "tessdata-dir", "Tesseract data directory", cxxopts::value<std::vector<std::string>>(), "PATH")(
        "sandbox-check",
        "Activate the sandbox in this short-lived process and report its status; use --sandbox-check=json for JSON "
        "output",
        cxxopts::value<std::string>()->implicit_value("human"),
        "FORMAT")("parent-pid", "IPC peer PID when launched by Bubblewrap", cxxopts::value<int>(), "PID")(
        "bwrap", "Reuse namespaces provided by Bubblewrap")("h,help", "Print usage")("version", "Print version");
    options.custom_help("[OPTION...]");
    return options;
}

// =============================================================================
// Sandbox Status Formatting
// =============================================================================

std::string escapeJsonString(const std::string& value)
{
    std::string out;
    out.reserve(value.size() + 8);
    for (char c : value) {
        switch (c) {
        case '\"':
            out += "\\\"";
            break;
        case '\\':
            out += "\\\\";
            break;
        case '\n':
            out += "\\n";
            break;
        case '\r':
            out += "\\r";
            break;
        case '\t':
            out += "\\t";
            break;
        default:
            if (static_cast<unsigned char>(c) < JsonControlCharLimit) {
                char buf[7];
                std::snprintf(buf, sizeof(buf), "\\u%04x", static_cast<unsigned char>(c));
                out += buf;
            } else
                out += c;
        }
    }
    return out;
}

void printSandboxStatusHuman(const ::paperbox::model::SandboxStatus& status)
{
    std::cout << "Sandbox: " << status.platform << " profile=" << status.profile
              << " isolation=" << ::paperbox::model::isolationLevelName(::paperbox::model::isolation(status)) << "\n";
    for (const auto& protection : status.protections)
        std::cout << "  " << protection.id << ": " << ::paperbox::model::protectionStateName(protection.state)
                  << " required=" << protection.required << " version=" << protection.version << "\n";
    for (const auto& diagnostic : status.diagnostics)
        std::cout << "  " << diagnostic << "\n";
    std::cout.flush();
}

void printSandboxStatusJson(const ::paperbox::model::SandboxStatus& status)
{
    std::cout << "{\"platform\":\"" << escapeJsonString(status.platform) << "\",\"profile\":\""
              << escapeJsonString(status.profile) << "\",\"isolation\":\""
              << ::paperbox::model::isolationLevelName(::paperbox::model::isolation(status)) << '\"'
              << ",\"policySatisfied\":" << (status.isFullyHardened() ? "true" : "false") << ",\"protections\":[";
    bool first = true;
    for (const auto& p : status.protections) {
        if (!first)
            std::cout << ',';
        first = false;
        std::cout << "{\"id\":\"" << escapeJsonString(p.id) << "\",\"category\":\""
                  << ::paperbox::model::protectionCategoryName(p.category) << "\",\"state\":\""
                  << ::paperbox::model::protectionStateName(p.state)
                  << "\",\"required\":" << (p.required ? "true" : "false") << ",\"version\":\""
                  << escapeJsonString(p.version) << "\",\"diagnostic\":\"" << escapeJsonString(p.diagnostic) << "\"}";
    }
    std::cout << "],\"diagnostics\":[";
    first = true;
    for (const auto& diagnostic : status.diagnostics) {
        if (!first)
            std::cout << ',';
        first = false;
        std::cout << '\"' << escapeJsonString(diagnostic) << '\"';
    }
    std::cout << "]}\n";
    std::cout.flush();
}

} // namespace

// =============================================================================
// Worker Startup & Server Execution
// =============================================================================

/// Entry point for the isolated MuPDF rendering worker subprocess.
///
/// Lifecycle Overview:
/// 1. Parse IPC endpoint arguments (`--socket` for framed serialized control messages, `--fd-socket` for SCM_RIGHTS FD
/// transfers).
/// 2. Establish connection to the parent generator process via the auxiliary FD channel socket.
/// 3. Bind and listen on the primary control domain socket to accept plugin commands.
/// 4. Lockdown the process using Linux Landlock, Seccomp-BPF filters, resource limits, and namespace drops.
/// 5. Enter the non-blocking polling event loop in `WorkerServer::run` until termination or parent disconnect.
int main(int argc, char* argv[])
{
    std::vector<std::string> readOnlyDirectories{makeAbsolutePath(DefaultTessDataDirectory),
                                                 makeAbsolutePath(SignatureFontDirectory)};
    std::vector<std::string> tessDataDirectories;
    auto options = makeWorkerOptions();
    cxxopts::ParseResult result;
    int parentPid = ::getppid();
    bool useBubblewrap = false;
    try {
        result = options.parse(argc, argv);
        if (result.count("help")) {
            std::cout << options.help() << "\n";
            std::cout << "Launch this program through the Paperbox host library.\n";
            std::cout << "When --sandbox-check is given, no IPC sockets are required.\n";
            return 0;
        }
        if (result.count("version")) {
            std::cout << "paperbox-worker " << ::paperbox::internal::ipc::COMPAT << "\nMuPDF " << FZ_VERSION << "\n";
            return 0;
        }
        if (result.count("tessdata-dir")) {
            for (const auto& directory : result["tessdata-dir"].as<std::vector<std::string>>()) {
                const auto path = makeAbsolutePath(directory);
                appendUniquePath(tessDataDirectories, path);
                appendUniquePath(readOnlyDirectories, path);
            }
        }
        appendUniquePath(tessDataDirectories, makeAbsolutePath(DefaultTessDataDirectory));
        useBubblewrap = result.count("bwrap") != 0;
        if (useBubblewrap != (result.count("parent-pid") != 0))
            throw cxxopts::exceptions::incorrect_argument_type("--bwrap and --parent-pid must be supplied together");
        if (useBubblewrap) {
            parentPid = result["parent-pid"].as<int>();
            if (parentPid <= 0 || result.count("sandbox-check"))
                throw cxxopts::exceptions::incorrect_argument_type("invalid Bubblewrap IPC launch");
        }
        if (result.count("sandbox-check")) {
            if (result.count("sandbox-check") > 1)
                throw cxxopts::exceptions::incorrect_argument_type("sandbox-check may be specified only once");
            if (!result.unmatched().empty())
                throw cxxopts::exceptions::incorrect_argument_type(
                    "sandbox-check accepts no positional arguments; use --sandbox-check=json for JSON output");
            const std::string format = result["sandbox-check"].as<std::string>();
            if (format != "human" && format != "json")
                throw cxxopts::exceptions::incorrect_argument_type(
                    "sandbox-check: expected no format or '=json', got '" + format + "'");
            const bool json = (format == "json");
            // Preserve output for the report even in Release, which redirects
            // and closes nonessential inherited descriptors.
            const std::vector<int> preserve{STDOUT_FILENO, STDERR_FILENO};
            const auto status = ::paperbox::worker::sandbox::activate(readOnlyDirectories, preserve);
            if (json)
                printSandboxStatusJson(status);
            else
                printSandboxStatusHuman(status);
            if (status.isFullyHardened())
                return 0;
            if (status.isPartiallyActive())
                return 1;
            return 2;
        }
        if (!result.count("socket")) {
            throw cxxopts::exceptions::missing_argument("socket");
        }
        if (!result.count("fd-socket")) {
            throw cxxopts::exceptions::missing_argument("fd-socket");
        }
    } catch (const cxxopts::exceptions::exception& error) {
        std::cerr << "error: " << error.what() << "\n\n" << options.help() << "\n";
        return 2;
    } catch (const std::exception& error) {
        std::cerr << "error: " << error.what() << "\n\n" << options.help() << "\n";
        return 2;
    }
    const auto socketPath = result["socket"].as<std::string>();
    const auto fdSocketPath = result["fd-socket"].as<std::string>();

#ifdef PAPERBOX_HAVE_DJVU
    // DjVuLibre loads locale catalogs on its first context. Initialize it
    // before sandbox activation and before receiving any document data.
    if (auto* context = ddjvu_context_create("paperbox-worker"))
        ddjvu_context_release(context);
#endif

    // Step 2: Connect auxiliary file descriptor channel to the parent generator process.
    // This channel uses SCM_RIGHTS to receive document file descriptors and shared memory frames.
    ::paperbox::internal::ipc::FdChannel fdChannel;
    std::string error;
    if (!fdChannel.connect(fdSocketPath.c_str(), &error, parentPid)) {
        PAPERBOX_LOG(critical, "paperbox::worker", std::string("failed to connect FD channel: ") + error);
        return 2;
    }

    // Step 3: Create and start control socket listener to service RPC commands.
    ::paperbox::worker::runtime::WorkerServer server(socketPath.c_str(), &fdChannel, {}, parentPid,
                                                     std::move(tessDataDirectories));
    if (!server.listen(&error)) {
        PAPERBOX_LOG(critical, "paperbox::worker", std::string("failed to start control socket: ") + error);
        return 2;
    }

    // Step 4: Activate namespaces, resource limits, Landlock, and Seccomp.
    // Landlock allows read-only access to configured Tesseract data and the
    // bundled signature font. Document and output access use descriptors
    // transferred over the FD channel; Seccomp prevents creating new filesystem
    // or network endpoints.
    const std::vector<int> preservedFds = {fdChannel.fd(), server.controlSocketFd()};
    const auto sandbox = ::paperbox::worker::sandbox::activate(readOnlyDirectories, preservedFds, useBubblewrap);
    server.setSandboxStatus(sandbox);

    // Best-effort sandboxing is intentional: worker availability is preferred
    // on hosts where some Linux hardening controls are unavailable. The parent
    // can inspect the degraded status reported through Ping.
    if (sandbox.isPartiallyActive()) {
        PAPERBOX_LOG(warning, "paperbox::worker", std::string("sandbox partially active; profile=") + sandbox.profile);
    } else if (!sandbox.isFullyHardened()) {
        PAPERBOX_LOG(critical, "paperbox::worker", std::string("worker unconfined; profile=") + sandbox.profile);
    }

    // Step 5: Enter main multiplexing event loop, handling requests until client disconnects or exits.
    return server.run(&error);
}
