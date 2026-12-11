// SPDX-FileCopyrightText: 2026 l4rzy <me@23ro.org>
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef PAPERBOX_MODEL_SANDBOX_STATUS_HPP
#define PAPERBOX_MODEL_SANDBOX_STATUS_HPP
#include <algorithm>
#include <cstdint>
#include <string>
#include <vector>

namespace paperbox::model {

/// Groups reported protections by the resource or operation they constrain.
enum class ProtectionCategory : std::uint8_t {
    Filesystem,
    Network,
    Syscall,
    Process,
    Resources,
    Memory,
    Transport,
    Other
};
/// Result of detecting or applying an individual protection.
enum class ProtectionState : std::uint8_t { Unknown, Enforced, Unavailable, Disabled, Failed };
/// One protection and whether the active profile requires it.
struct ProtectionStatus {
    /// Open platform-qualified protection ID.
    std::string id;
    /// Resource or operation constrained by the protection.
    ProtectionCategory category = ProtectionCategory::Other;
    /// Result of detecting or applying the protection.
    ProtectionState state = ProtectionState::Unknown;
    /// Whether the active sandbox profile requires this protection.
    bool required = false;
    /// Platform-provided protection version, when available.
    std::string version;
    /// Diagnostic detail for unavailable or failed protections.
    std::string diagnostic;
};

/// Worker-reported sandbox profile and protection results.
struct SandboxStatus {
    /// Platform name reported by the worker.
    std::string platform;
    /// Active sandbox profile name.
    std::string profile;
    /// Individual protection results.
    std::vector<ProtectionStatus> protections;
    /// Additional sandbox diagnostics reported by the worker.
    std::vector<std::string> diagnostics;

    /// A named platform and profile must report at least one required protection.
    /// Every required protection must have an ID and be enforced.
    [[nodiscard]] bool isFullyHardened() const noexcept
    {
        return !platform.empty() && !profile.empty() &&
               std::any_of(protections.begin(), protections.end(), [](const auto& p) { return p.required; }) &&
               std::all_of(protections.begin(), protections.end(), [](const auto& p) {
                   return !p.required || (!p.id.empty() && p.state == ProtectionState::Enforced);
               });
    }

    /// True when at least one required protection is enforced and the full check fails.
    [[nodiscard]] bool isPartiallyActive() const noexcept
    {
        return !isFullyHardened() && std::any_of(protections.begin(), protections.end(), [](const auto& p) {
            return p.required && p.state == ProtectionState::Enforced;
        });
    }
};

} // namespace paperbox::model
#endif
