// SPDX-FileCopyrightText: 2026 l4rzy <me@23ro.org>
// SPDX-License-Identifier: GPL-3.0-or-later

#include "engine/djvu/document.hpp"
#include "internal/model/validation_helpers.hpp"
#include "sys/operation_budget.hpp"

#include <algorithm>
#include <array>
#include <libdjvu/miniexp.h>
#include <memory>
#include <string_view>

namespace paperbox::worker::engine {

std::vector<TextBox> DjvuDocument::textBoxes(int page, double dpiX, double dpiY, std::size_t maxBoxes, bool,
                                             std::string* error) const
{
    const sys::OperationBudget budget(sys::OperationBudget::CpuScope::Process);
    if (!model::isValidDpi(dpiX, dpiY)) {
        fail(error, "invalid DjVu text request");
        return {};
    }
    ddjvu_pageinfo_t info{};
    if (!loadPageInfo(page, info, error))
        return {};
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
    miniexp_t expression;
    while ((expression = ddjvu_document_get_pagetext(m_document, page, "word")) == miniexp_dummy)
        if (!waitStep(deadline, error))
            return {};
    auto release = [this](auto* value) { ddjvu_miniexp_release(m_document, value); };
    const std::unique_ptr<miniexp_s, decltype(release)> owned(expression, release);
    if (expression == miniexp_nil)
        return {};
    if (miniexp_symbolp(expression)) {
        fail(error, "DjVu text decoding failed");
        return {};
    }
    const int rotation = info.rotation & 3;
    const double width = rotation & 1 ? info.height : info.width;
    const double height = rotation & 1 ? info.width : info.height;
    const auto transform = [&](double x, double y) -> model::Point {
        y = height - y;
        switch (rotation) {
        case 1:
            return {y, width - x};
        case 2:
            return {width - x, height - y};
        case 3:
            return {height - y, x};
        default:
            return {x, y};
        }
    };
    std::vector<TextBox> result;
    std::size_t nodes = 0;
    ByteBudget textBudget{16U * 1024U * 1024U};
    // Read fixed headers and walk child lists incrementally, avoiding unbounded
    // miniexp_length/nth scans. Leaf strings also support line-only text layers.
    const auto visit = [&](auto&& self, miniexp_t node, unsigned depth) -> bool {
        if (++nodes > 1'000'000 || depth > internal::protocol::limit::MaxDepth)
            return fail(error, "resource limit: DjVu text hierarchy exceeded");
        std::array<miniexp_t, 5> header;
        for (auto& field : header) {
            if (!miniexp_consp(node))
                return fail(error, "invalid DjVu text zone");
            field = miniexp_car(node);
            node = miniexp_cdr(node);
        }
        if (!miniexp_symbolp(header[0]))
            return fail(error, "invalid DjVu text zone type");
        for (std::size_t i = 1; i < header.size(); ++i)
            if (!miniexp_numberp(header[i]))
                return fail(error, "invalid DjVu text coordinates");
        const auto start = result.size();
        const char* name = miniexp_to_name(header[0]);
        if (!name)
            return fail(error, "invalid DjVu text zone type");
        const std::string_view kind(name);
        while (miniexp_consp(node)) {
            if (++nodes > 1'000'000)
                return fail(error, "resource limit: DjVu text hierarchy exceeded");
            const auto child = miniexp_car(node);
            node = miniexp_cdr(node);
            if (miniexp_stringp(child)) {
                const char* text = nullptr;
                const auto length = miniexp_to_lstr(child, &text);
                if (!length)
                    continue;
                if (length > limit::MaxTextBytes || !textBudget.charge(length + 1) || result.size() >= maxBoxes)
                    return fail(error, "resource limit: DjVu text size exceeded");
                const double x0 = std::clamp<double>(miniexp_to_int(header[1]), 0, width);
                const double y0 = std::clamp<double>(miniexp_to_int(header[2]), 0, height);
                const double x1 = std::clamp<double>(miniexp_to_int(header[3]), 0, width);
                const double y1 = std::clamp<double>(miniexp_to_int(header[4]), 0, height);
                if (x1 <= x0 || y1 <= y0)
                    continue;
                const auto a = transform(x0, y0);
                const auto b = transform(x1, y1);
                std::string value(text, length);
                if (kind == "word")
                    value += ' ';
                result.push_back({std::move(value), std::min(a.x, b.x) * dpiX / info.dpi,
                                  std::min(a.y, b.y) * dpiY / info.dpi, std::max(a.x, b.x) * dpiX / info.dpi,
                                  std::max(a.y, b.y) * dpiY / info.dpi, false});
            } else if (!self(self, child, depth + 1)) {
                return false;
            }
        }
        if (node != miniexp_nil)
            return fail(error, "invalid DjVu text list");
        if ((kind == "line" || kind == "page") && result.size() > start) {
            auto& last = result.back();
            if (!last.text.empty() && last.text.back() == ' ')
                last.text.pop_back();
            last.endOfLine = true;
        }
        return true;
    };
    if (!visit(visit, expression, 0))
        return {};
    return result;
}

} // namespace paperbox::worker::engine
