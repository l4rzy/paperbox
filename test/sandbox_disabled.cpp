// SPDX-License-Identifier: GPL-3.0-or-later
#include "internal/model/sandbox_status.hpp"
#include "sys/sandbox.hpp"
#include <iostream>

int main()
{
    // The test target compiles activation with sandboxing disabled. Never modify
    // the test runner's privileges, namespaces, descriptors or resource limits.
    const auto status = paperbox::worker::sandbox::activate({ });
    if (status.platform != "linux" || status.profile != "paperbox.linux.v1" || status.isFullyHardened()
        || status.isPartiallyActive() || ::paperbox::model::isolation(status) != ::paperbox::model::IsolationLevel::None
        || status.protections.size() != 6 || status.diagnostics.empty())
        return 1;
    for (const auto& protection : status.protections) {
        if (protection.state != ::paperbox::model::ProtectionState::Disabled || protection.id.empty()) {
            std::cerr << "incorrect disabled sandbox report\n";
            return 1;
        }
    }
    return 0;
}
