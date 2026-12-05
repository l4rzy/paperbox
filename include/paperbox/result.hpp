// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <expected>
#include <paperbox/model/types.hpp>
#include <string>

namespace paperbox
{

/// Stable category for program logic and a diagnostic for display or logging.
struct OperationError {
    model::ErrorCode code = model::ErrorCode::Internal;
    std::string message;
};

template <class T> using Result = std::expected<T, OperationError>;

} // namespace paperbox
