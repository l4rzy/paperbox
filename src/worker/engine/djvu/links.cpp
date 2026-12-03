// SPDX-FileCopyrightText: 2026 l4rzy <me@23ro.org>
// SPDX-License-Identifier: GPL-3.0-or-later

#include "engine/djvu/document.hpp"
#include "sys/operation_budget.hpp"

#include <algorithm>
#include <charconv>
#include <libdjvu/miniexp.h>
#include <limits>
#include <memory>
#include <string_view>

namespace paperbox::worker::engine {
namespace {

bool symbolIs(miniexp_t expression, std::string_view name)
{
    const auto* value = miniexp_symbolp(expression) ? miniexp_to_name(expression) : nullptr;
    return value && name == value;
}

// The caller bounds the index; never scan arbitrary annotation lists for length.
miniexp_t field(miniexp_t expression, unsigned index)
{
    while (index-- && miniexp_consp(expression))
        expression = miniexp_cdr(expression);
    return miniexp_car(expression);
}

bool decodePageName(std::string_view encoded, std::string& result)
{
    for (std::size_t i = 0; i < encoded.size(); ++i) {
        char value = encoded[i];
        if (value == '%') {
            if (encoded.size() - i < 3)
                return false;
            unsigned byte = 0;
            const auto parsed = std::from_chars(encoded.data() + i + 1, encoded.data() + i + 3, byte, 16);
            if (parsed.ec != std::errc() || parsed.ptr != encoded.data() + i + 3)
                return false;
            value = static_cast<char>(byte);
            i += 2;
        }
        if (value == '\0')
            return false;
        result += value;
    }
    return true;
}

} // namespace

bool DjvuDocument::loadPageNames(std::string* error) const
{
    if (m_pageNamesLoaded)
        return true;
    std::map<std::string, int, std::less<>> names;
    ByteBudget budget;
    const int count = ddjvu_document_get_filenum(m_document);
    if (count < 0 || count > 1'000'000)
        return fail(error, "resource limit: DjVu component count exceeded");
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
    for (int file = 0; file < count; ++file) {
        ddjvu_fileinfo_t info{};
        ddjvu_status_t status;
        while ((status = ddjvu_document_get_fileinfo(m_document, file, &info)) < DDJVU_JOB_OK)
            if (!waitStep(deadline, error))
                return false;
        if (status != DDJVU_JOB_OK)
            return fail(error, "could not read DjVu page names");
        if (info.type != 'P' || info.pageno < 0 || info.pageno >= m_pageCount)
            continue;
        for (const auto* name : {info.title, info.name, info.id}) {
            if (!name || !*name)
                continue;
            if (!budget.charge(sizeof(decltype(names)::value_type)) ||
                !budget.chargeText(name, limit::MaxLinkStringBytes))
                return fail(error, "resource limit: DjVu page names exceeded");
            if (name == info.id)
                names.insert_or_assign(name, info.pageno);
            else
                names.try_emplace(name, info.pageno);
        }
    }
    m_pageNames = std::move(names);
    m_pageNamesLoaded = true;
    return true;
}

ResolvedLink DjvuDocument::resolveLink(const std::string& uri, std::string* error) const
{
    const sys::OperationBudget budget(sys::OperationBudget::CpuScope::Process);
    return resolvePageLink(uri, -1, error);
}

ResolvedLink DjvuDocument::resolvePageLink(const std::string& uri, int sourcePage, std::string* error) const
{
    ResolvedLink result;
    if (!isOpen() || uri.empty() || uri.size() > limit::MaxLinkStringBytes || uri.find('\0') != std::string::npos)
        return result;
    result.uri = uri;
    std::string_view target(uri);
    if (target.front() == '#') {
        target.remove_prefix(1);
    } else if (target.starts_with("?page=")) {
        target.remove_prefix(6);
        target = target.substr(0, target.find('&'));
        if (target.empty())
            return result;
    } else if (target.front() == '?') {
        return result; // Unsupported viewer options are not external URLs.
    } else {
        result.external = true;
        result.valid = true;
        return result;
    }
    std::string name;
    if (!decodePageName(target, name))
        return result;
    std::string_view number(name);
    const bool relative = !number.empty() && (number.front() == '+' || number.front() == '-');
    if (!number.empty() && number.front() == '+')
        number.remove_prefix(1);
    if (relative && (number.empty() || number.front() == '+' || (name.front() == '+' && number.front() == '-')))
        return result;
    std::int64_t page = 0;
    const auto parsed = std::from_chars(number.data(), number.data() + number.size(), page);
    if (!number.empty() && parsed.ptr == number.data() + number.size()) {
        if (parsed.ec != std::errc() || page < -m_pageCount || page > m_pageCount)
            return result;
        if (relative && sourcePage < 0)
            return result;
        page = relative ? sourcePage + page : page - 1;
    } else if (name.empty()) {
        page = sourcePage;
    } else {
        if (relative || !loadPageNames(error))
            return result;
        const auto found = m_pageNames.find(name);
        if (found == m_pageNames.end())
            return result;
        page = found->second;
    }
    if (page >= 0 && page < m_pageCount) {
        result.viewport.page = static_cast<std::int32_t>(page);
        result.valid = true;
    }
    return result;
}

std::vector<Link> DjvuDocument::extractLinks(int page, std::string* error, ExtractionBudgets* budgets) const
{
    const sys::OperationBudget budget(sys::OperationBudget::CpuScope::Process);
    ddjvu_pageinfo_t info{};
    if (!loadPageInfo(page, info, error))
        return {};
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
    miniexp_t expression;
    while ((expression = ddjvu_document_get_pageanno(m_document, page)) == miniexp_dummy)
        if (!waitStep(deadline, error))
            return {};
    auto release = [this](auto* value) { ddjvu_miniexp_release(m_document, value); };
    const std::unique_ptr<miniexp_s, decltype(release)> owned(expression, release);
    if (!miniexp_listp(expression)) {
        fail(error, "DjVu annotation decoding failed");
        return {};
    }
    ExtractionBudgets local;
    auto& bytes = (budgets ? *budgets : local).links;
    std::vector<Link> result;
    std::size_t entries = 0;
    for (auto cursor = expression; cursor != miniexp_nil; cursor = miniexp_cdr(cursor)) {
        if (!miniexp_consp(cursor) || ++entries > limit::MaxPageLinks) {
            fail(error, "resource limit: DjVu annotation count exceeded");
            return {};
        }
        const auto entry = miniexp_car(cursor);
        if (!symbolIs(field(entry, 0), "maparea"))
            continue;
        auto url = field(entry, 1);
        if (symbolIs(field(url, 0), "url"))
            url = field(url, 1);
        if (!miniexp_stringp(url))
            continue;
        const char* text = nullptr;
        const auto length = miniexp_to_lstr(url, &text);
        if (length > limit::MaxLinkStringBytes) {
            fail(error, "resource limit: DjVu link string exceeded");
            return {};
        }
        if (!length)
            continue;
        const auto area = field(entry, 3);
        double x0 = std::numeric_limits<double>::infinity(), y0 = x0, x1 = -x0, y1 = -x0;
        if (symbolIs(field(area, 0), "rect") || symbolIs(field(area, 0), "oval")) {
            bool numeric = true;
            for (unsigned i = 1; i <= 4; ++i)
                numeric &= miniexp_numberp(field(area, i));
            if (!numeric)
                continue;
            x0 = miniexp_to_int(field(area, 1));
            y0 = miniexp_to_int(field(area, 2));
            const double width = miniexp_to_int(field(area, 3));
            const double height = miniexp_to_int(field(area, 4));
            if (width <= 0 || height <= 0)
                continue;
            x1 = x0 + width;
            y1 = y0 + height;
        } else if (symbolIs(field(area, 0), "poly")) {
            std::size_t points = 0;
            bool malformed = false;
            auto coordinates = miniexp_cdr(area);
            while (miniexp_consp(coordinates)) {
                if (++points > limit::MaxAnnotationPoints) {
                    fail(error, "resource limit: DjVu link polygon exceeded");
                    return {};
                }
                const auto x = miniexp_car(coordinates);
                coordinates = miniexp_cdr(coordinates);
                const auto y = miniexp_car(coordinates);
                if (!miniexp_consp(coordinates) || !miniexp_numberp(x) || !miniexp_numberp(y)) {
                    malformed = true;
                    break;
                }
                coordinates = miniexp_cdr(coordinates);
                x0 = std::min(x0, double(miniexp_to_int(x)));
                x1 = std::max(x1, double(miniexp_to_int(x)));
                y0 = std::min(y0, double(miniexp_to_int(y)));
                y1 = std::max(y1, double(miniexp_to_int(y)));
            }
            if (malformed || coordinates != miniexp_nil || points < 3)
                continue;
        } else {
            continue;
        }
        x0 = std::clamp(x0 / info.width, 0.0, 1.0);
        x1 = std::clamp(x1 / info.width, 0.0, 1.0);
        const double top = std::clamp(1.0 - y1 / info.height, 0.0, 1.0);
        const double bottom = std::clamp(1.0 - y0 / info.height, 0.0, 1.0);
        if (x1 <= x0 || bottom <= top)
            continue;
        if (!bytes.charge(sizeof(Link)) || !bytes.charge(length)) {
            fail(error, ExtractionBudgetError);
            return {};
        }
        // Annotation coordinates already include the embedded page rotation.
        std::string linkError;
        auto target = resolvePageLink(std::string(text, length), page, &linkError);
        if (!linkError.empty()) {
            fail(error, linkError);
            return {};
        }
        if (target.valid)
            result.push_back({x0, top, x1, bottom, std::move(target)});
    }
    return result;
}

} // namespace paperbox::worker::engine
