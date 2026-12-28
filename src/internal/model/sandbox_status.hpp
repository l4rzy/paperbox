// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <paperbox/model/sandbox_status.hpp>
#include <string_view>

namespace paperbox::model {

enum class IsolationLevel : std::uint8_t { Unknown, Full, Degraded, None };

[[nodiscard]] constexpr std::string_view protectionStateName(ProtectionState state) noexcept
{
    switch (state) {
    case ProtectionState::Unknown:
        return "unknown";
    case ProtectionState::Enforced:
        return "enforced";
    case ProtectionState::Unavailable:
        return "unavailable";
    case ProtectionState::Disabled:
        return "disabled";
    case ProtectionState::Failed:
        return "failed";
    }
    return "unknown";
}

[[nodiscard]] constexpr std::string_view protectionCategoryName(ProtectionCategory category) noexcept
{
    switch (category) {
    case ProtectionCategory::Filesystem:
        return "filesystem";
    case ProtectionCategory::Network:
        return "network";
    case ProtectionCategory::Syscall:
        return "syscall";
    case ProtectionCategory::Process:
        return "process";
    case ProtectionCategory::Resources:
        return "resources";
    case ProtectionCategory::Memory:
        return "memory";
    case ProtectionCategory::Transport:
        return "transport";
    case ProtectionCategory::Other:
        return "other";
    }
    return "other";
}

[[nodiscard]] constexpr std::string_view isolationLevelName(IsolationLevel level) noexcept
{
    switch (level) {
    case IsolationLevel::Unknown:
        return "unknown";
    case IsolationLevel::Full:
        return "full";
    case IsolationLevel::Degraded:
        return "degraded";
    case IsolationLevel::None:
        return "none";
    }
    return "unknown";
}

[[nodiscard]] inline IsolationLevel isolation(const SandboxStatus& status) noexcept
{
    if (status.platform.empty() || status.profile.empty())
        return IsolationLevel::Unknown;
    if (status.isFullyHardened())
        return IsolationLevel::Full;
    if (status.isPartiallyActive())
        return IsolationLevel::Degraded;
    if (status.protections.empty()
        || std::any_of(status.protections.begin(), status.protections.end(), [](const auto& p) {
               return p.required && p.state == ProtectionState::Unknown;
           }))
        return IsolationLevel::Unknown;
    return IsolationLevel::None;
}

} // namespace paperbox::model
