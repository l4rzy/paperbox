// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <paperbox/model/export.hpp>
#include <string_view>

namespace paperbox::model {

bool isValidExportOptions(const ExportOptions& options, std::string_view* reason = nullptr) noexcept;

} // namespace paperbox::model
