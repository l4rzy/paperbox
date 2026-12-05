// SPDX-FileCopyrightText: 2026 l4rzy <me@23ro.org>
// SPDX-License-Identifier: GPL-3.0-or-later

#include "engine/djvu/document.hpp"

#include "engine/constants.hpp"
#include "engine/theming/palette.hpp"
#include "sys/operation_budget.hpp"

#include <array>
#include <bit>
#include <cerrno>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <thread>
#include <unistd.h>
#include <utility>

namespace paperbox::worker::engine {

bool DjvuDocument::processMessages(std::string* error) const
{
    bool success = true;
    while (const auto* message = ddjvu_message_peek(m_context.get())) {
        if (message->m_any.tag == DDJVU_ERROR) {
            fail(error, message->m_error.message);
            success = false;
        } else if (message->m_any.tag == DDJVU_NEWSTREAM && message->m_newstream.streamid != 0) {
            ddjvu_stream_close(message->m_any.document, message->m_newstream.streamid, true);
            fail(error, "indirect DjVu documents are not supported");
            success = false;
        }
        ddjvu_message_pop(m_context.get());
    }
    return success;
}

bool DjvuDocument::waitStep(Deadline deadline, std::string* error) const
{
    if (std::chrono::steady_clock::now() >= deadline) {
        // Decoder jobs do not implement ddjvu_job_stop. Never leave an
        // unresponsive decoding thread running after its budget is disarmed.
        ::_exit(EXIT_FAILURE);
    }
    const bool success = processMessages(error);
    // Do not use ddjvu_message_wait: it has no timeout or cancellation support.
    std::this_thread::sleep_for(std::chrono::milliseconds(1));
    return success;
}

bool DjvuDocument::waitJob(ddjvu_job_t* job, fz_cookie* cookie, std::string* error) const
{
    const auto deadline = std::chrono::steady_clock::now() + DecodeTimeout;
    auto status = ddjvu_job_status(job);
    bool success = true;
    while (status < DDJVU_JOB_OK) {
        // Cancellation discards the result, but decoding must finish while
        // the operation budget is still armed. ddjvu_job_stop is a no-op here.
        success = waitStep(deadline, error) && success;
        status = ddjvu_job_status(job);
    }
    if (!processMessages(error) || !success)
        return false;
    if (status != DDJVU_JOB_OK)
        return fail(error, "DjVu decoding failed");
    return !(cookie && cookie->abort) || fail(error, "render cancelled");
}

bool DjvuDocument::openFd(int fd, std::string, std::string* error)
{
    // Decoder work runs on library threads, so charge process-wide CPU here.
    const sys::OperationBudget budget(sys::OperationBudget::CpuScope::Process);
    sys::FileDescriptor input(fd);
    close();
    Context context(ddjvu_context_create("paperbox-worker"), ddjvu_context_release);
    if (!context)
        return fail(error, "could not create DjVu context");
    m_document.reset(ddjvu_document_create(context.get(), nullptr, false));
    if (!m_document)
        return fail(error, "could not create DjVu decoder");
    m_context = std::move(context);
    std::array<char, 65536> buffer;
    off_t offset = 0;
    bool suppliedInput = true;
    for (;;) {
        const auto count = ::pread(input.get(), buffer.data(), buffer.size(), offset);
        if (count < 0 && errno == EINTR)
            continue;
        if (count < 0) {
            fail(error, std::strerror(errno));
            suppliedInput = false;
            break;
        }
        if (count == 0)
            break;
        ddjvu_stream_write(m_document.get(), 0, buffer.data(), static_cast<unsigned long>(count));
        offset += count;
        if (!processMessages(error)) {
            suppliedInput = false;
            break;
        }
    }
    ddjvu_stream_close(m_document.get(), 0, !suppliedInput);
    if (!waitJob(ddjvu_document_job(m_document.get()), nullptr, suppliedInput ? error : nullptr) || !suppliedInput) {
        close();
        return false;
    }
    const auto kind = ddjvu_document_get_type(m_document.get());
    if (kind != DDJVU_DOCTYPE_SINGLEPAGE && kind != DDJVU_DOCTYPE_BUNDLED) {
        close();
        return fail(error, "indirect DjVu documents are not supported");
    }
    m_pageCount = ddjvu_document_get_pagenum(m_document.get());
    if (m_pageCount <= 0) {
        close();
        return fail(error, "DjVu document has no usable pages");
    }
    // Masks describe native words; the shared buffer always contains RGBA bytes.
    unsigned int masks[4] = {0xff, 0xff00, 0xff0000, 0xff000000};
    if constexpr (std::endian::native == std::endian::big) {
        masks[0] = 0xff000000;
        masks[1] = 0xff0000;
        masks[2] = 0xff00;
        masks[3] = 0xff;
    }
    m_format.reset(ddjvu_format_create(DDJVU_FORMAT_RGBMASK32, 4, masks));
    if (!m_format) {
        close();
        return fail(error, "could not create DjVu pixel format");
    }
    ddjvu_format_set_row_order(m_format.get(), true);
    ddjvu_format_set_y_direction(m_format.get(), true);
    return true;
}

void DjvuDocument::close() noexcept
{
    m_format.reset();
    m_document.reset();
    m_context.reset();
    m_pageCount = 0;
    m_pageNames.clear();
    m_pageNamesLoaded = false;
}

bool DjvuDocument::loadPageInfo(int page, ddjvu_pageinfo_t& info, std::string* error) const
{
    if (!isOpen() || page < 0 || page >= m_pageCount)
        return fail(error, "page is unavailable");
    const auto deadline = std::chrono::steady_clock::now() + DecodeTimeout;
    ddjvu_status_t status;
    bool success = true;
    while ((status = ddjvu_document_get_pageinfo(m_document.get(), page, &info)) < DDJVU_JOB_OK)
        success = waitStep(deadline, error) && success;
    if (!processMessages(error) || !success)
        return false;
    if (status != DDJVU_JOB_OK || info.width <= 0 || info.height <= 0 || info.dpi <= 0)
        return fail(error, "invalid DjVu page geometry");
    return true;
}

PageGeometry DjvuDocument::pageGeometry(int page, std::string* error) const
{
    const sys::OperationBudget budget(sys::OperationBudget::CpuScope::Process);
    ddjvu_pageinfo_t info{};
    if (!loadPageInfo(page, info, error))
        return {};
    // ddjvu_document_get_pageinfo already applies the initial orientation.
    return {info.width * constant::PointsPerInch / info.dpi, info.height * constant::PointsPerInch / info.dpi, -1,
            std::to_string(page + 1)};
}

DocumentBase::PageDetails DjvuDocument::pageDetails(int page, std::string* error, bool includeLinks,
                                                    ExtractionBudgets* budgets) const
{
    PageDetails result;
    result.geometry = pageGeometry(page, error);
    if (includeLinks && result.geometry.widthPoints > 0)
        result.links = extractLinks(page, error, budgets);
    return result;
}

bool DjvuDocument::renderToBuffer(const RenderRequest& request, void* pixels, std::size_t stride,
                                  std::string* error) const
{
    const sys::OperationBudget budget(sys::OperationBudget::CpuScope::Process);
    if (!isOpen() || request.page < 0 || request.page >= m_pageCount || !pixels || request.width <= 0 ||
        request.height <= 0 || request.width > limit::MaxTiledRenderDimension ||
        request.height > limit::MaxTiledRenderDimension)
        return fail(error, "invalid DjVu render request");
    const auto tile = request.tile.value_or(RenderTile{0, 0, request.width, request.height});
    if (tile.x < 0 || tile.y < 0 || tile.width <= 0 || tile.height <= 0 || tile.width > request.width ||
        tile.height > request.height || tile.x > request.width - tile.width || tile.y > request.height - tile.height ||
        stride < static_cast<std::size_t>(tile.width) * 4 || stride % alignof(std::uint32_t) != 0 ||
        reinterpret_cast<std::uintptr_t>(pixels) % alignof(std::uint32_t) != 0 ||
        stride > limit::MaxSharedFrameBytes / static_cast<std::size_t>(tile.height))
        return fail(error, "invalid DjVu render buffer");
    if (request.cookie && request.cookie->abort)
        return fail(error, "render cancelled");
    auto release = [](ddjvu_page_t* page) { ddjvu_page_release(page); };
    std::unique_ptr<ddjvu_page_t, decltype(release)> page(ddjvu_page_create_by_pageno(m_document.get(), request.page),
                                                          release);
    if (!page)
        return fail(error, "could not create DjVu page");
    if (!waitJob(ddjvu_page_job(page.get()), request.cookie, error))
        return false;
    const ddjvu_rect_t full{0, 0, static_cast<unsigned>(request.width), static_cast<unsigned>(request.height)};
    const ddjvu_rect_t region{tile.x, tile.y, static_cast<unsigned>(tile.width), static_cast<unsigned>(tile.height)};
    if (!ddjvu_page_render(page.get(), DDJVU_RENDER_COLOR, &full, &region, m_format.get(), stride,
                           static_cast<char*>(pixels)))
        return fail(error, "DjVu rendering failed");
    const auto documentTheme = m_settings.documentTheme;
    bool mostlyDark = false;
    if (shouldInspectThemePage(documentTheme)) {
        // Inspect the whole page at a fixed scale so tile/zoom choices cannot
        // change whether this page is recolored or merely dimmed.
        alignas(std::uint32_t) std::array<unsigned char, theme::ThumbnailSize * theme::ThumbnailSize * 4> thumbnail;
        const ddjvu_rect_t probe{0, 0, theme::ThumbnailSize, theme::ThumbnailSize};
        if (!ddjvu_page_render(page.get(), DDJVU_RENDER_COLOR, &probe, &probe, m_format.get(), theme::ThumbnailSize * 4,
                               reinterpret_cast<char*>(thumbnail.data())))
            return fail(error, "DjVu theme inspection failed");
        mostlyDark =
            isMostlyDarkRgba(thumbnail.data(), theme::ThumbnailSize, theme::ThumbnailSize, theme::ThumbnailSize * 4);
    }
    auto* samples = static_cast<unsigned char*>(pixels);
    if (mostlyDark) {
        for (int row = 0; row < tile.height; ++row) {
            if (request.cookie && request.cookie->abort)
                return fail(error, "render cancelled");
            dimImageRow(samples + static_cast<std::size_t>(row) * stride, tile.width);
        }
    } else if (!applyBitmapTheme(samples, tile.width, tile.height, stride, documentTheme, request.cookie)) {
        return fail(error, "render cancelled");
    }
    return !(request.cookie && request.cookie->abort) || fail(error, "render cancelled");
}

DocumentMetadata DjvuDocument::metadata(const std::vector<std::string>&, std::string*) const
{
    return {.pageCount = m_pageCount, .mimeType = model::documentTypeToMime(type())};
}

} // namespace paperbox::worker::engine
