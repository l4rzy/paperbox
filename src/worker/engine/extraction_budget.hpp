// SPDX-FileCopyrightText: 2026 l4rzy <me@23ro.org>
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef PAPERBOX_WORKER_ENGINE_EXTRACTION_BUDGET_HPP
#define PAPERBOX_WORKER_ENGINE_EXTRACTION_BUDGET_HPP

#include <cstddef>
#include <cstring>

#include "internal/model/limits.hpp"

namespace paperbox::worker::engine {

// Shared across pages. Charge before allocating copied text or container storage.
struct ByteBudget {
    std::size_t remainingBytes = ::paperbox::limit::MaxAggregateMetadataBytes;

    bool charge(std::size_t bytes) noexcept
    {
        if (bytes > remainingBytes)
            return false;
        remainingBytes -= bytes;
        return true;
    }

    bool chargeText(const char* text, std::size_t maxBytes = ::paperbox::limit::MaxTextBytes) noexcept
    {
        if (!text)
            return true;
        const auto bytes = strnlen(text, maxBytes + 1);
        return bytes <= maxBytes && charge(bytes);
    }
};

// Keep independent limits while sharing their lifetime across document extraction.
struct ExtractionBudgets {
    ByteBudget forms { ::paperbox::limit::MaxAggregateFormTextBytes };
    ByteBudget metadata { ::paperbox::limit::MaxAggregateMetadataBytes };
    ByteBudget links { ::paperbox::limit::MaxAggregateMetadataBytes };
};

inline constexpr const char* ExtractionBudgetError = "resource limit: document metadata size exceeded";

} // namespace paperbox::worker::engine

#endif // PAPERBOX_WORKER_ENGINE_EXTRACTION_BUDGET_HPP
