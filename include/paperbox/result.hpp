// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <expected>
#include <paperbox/model/types.hpp>
#include <string>

namespace paperbox
{

/// Stable category for program logic and a diagnostic for display or logging.
struct OperationError {
    /// Stable category for program decisions.
    model::ErrorCode code = model::ErrorCode::Internal;
    /// Human-readable detail for display or logging.
    std::string message;
};

/// Expected value or structured operation error.
template <class T> using Result = std::expected<T, OperationError>;

} // namespace paperbox
