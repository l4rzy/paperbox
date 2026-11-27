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
    std::string id; // Open platform-qualified ID, never a cross-platform enum.
    ProtectionCategory category = ProtectionCategory::Other;
    ProtectionState state = ProtectionState::Unknown;
    bool required = false;
    std::string version, diagnostic;
};

/// Worker-reported sandbox profile and protection results.
struct SandboxStatus {
    std::string platform, profile;
    std::vector<ProtectionStatus> protections;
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
