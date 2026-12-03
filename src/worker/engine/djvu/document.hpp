// SPDX-FileCopyrightText: 2026 l4rzy <me@23ro.org>
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "engine/document_base.hpp"

#include <chrono>
#include <libdjvu/ddjvuapi.h>
#include <map>

namespace paperbox::worker::engine {

/// Read-only single-file DjVu backend. All input is supplied through the inherited FD.
class DjvuDocument final : public DocumentBase {
  public:
    ~DjvuDocument() override { close(); }

    model::DocumentType type() const noexcept override { return model::DocumentType::Djvu; }

    bool openFd(int fd, std::string displayName, std::string* error = nullptr) override;

    bool unlock(const std::string&, std::string* = nullptr) override { return isOpen(); }

    void close() noexcept override;

    void setPageCacheSuspended(bool) noexcept override {}

    bool isOpen() const noexcept override { return m_document && m_pageCount > 0; }

    bool isLocked() const noexcept override { return false; }

    int pageCount() const noexcept override { return m_pageCount; }

    PageGeometry pageGeometry(int page, std::string* error = nullptr) const override;
    PageDetails pageDetails(int page, std::string* error = nullptr, bool = true,
                            ExtractionBudgets* = nullptr) const override;
    bool renderToBuffer(const RenderRequest& request, void* pixels, std::size_t stride,
                        std::string* error = nullptr) const override;

    DocumentSettings settings() const noexcept override { return m_settings; }

    void setSettings(const DocumentSettings& settings) noexcept override { m_settings = settings; }

    std::vector<Annotation> extractAnnotations(int, std::string* = nullptr) const override { return {}; }

    std::vector<TextBox> textBoxes(int page, double dpiX, double dpiY, std::size_t maxBoxes, bool = false,
                                   std::string* error = nullptr) const override;

    ResolvedLink resolveLink(const std::string& uri, std::string* error = nullptr) const override;

    std::vector<Link> extractLinks(int page, std::string* error = nullptr,
                                   ExtractionBudgets* budgets = nullptr) const override;

    std::vector<OutlineNode> outline(std::string* = nullptr) const override { return {}; }

    DocumentMetadata metadata(const std::vector<std::string>& keys, std::string* = nullptr) const override;

  protected:
    bool writeExport(sys::FileDescriptor, const model::ExportOptions&, std::string* error,
                     const ExportProgressCallback&) override
    {
        return fail(error, "export is not supported for DjVu documents");
    }

  private:
    using Deadline = std::chrono::steady_clock::time_point;
    bool processMessages(std::string* error) const;
    bool waitStep(Deadline deadline, std::string* error) const;
    bool waitJob(ddjvu_job_t* job, fz_cookie* cookie, std::string* error) const;
    bool loadPageInfo(int page, ddjvu_pageinfo_t& info, std::string* error) const;
    ResolvedLink resolvePageLink(const std::string& uri, int sourcePage, std::string* error) const;
    bool loadPageNames(std::string* error) const;
    mutable std::map<std::string, int, std::less<>> m_pageNames;
    mutable bool m_pageNamesLoaded = false;
    ddjvu_context_t* m_context = nullptr;
    ddjvu_document_t* m_document = nullptr;
    ddjvu_format_t* m_format = nullptr;
    int m_pageCount = 0;
    DocumentSettings m_settings;
};

} // namespace paperbox::worker::engine
