// SPDX-FileCopyrightText: 2026 l4rzy <me@23ro.org>
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "engine/document_base.hpp"

#include <chrono>
#include <libdjvu/ddjvuapi.h>
#include <libdjvu/miniexp.h>
#include <map>
#include <memory>

namespace paperbox::worker::engine {

/// Read-only single-file DjVu backend. All input is supplied through the inherited FD.
class DjvuDocument final : public DocumentBase {
  public:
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

    std::vector<OutlineNode> outline(std::string* error = nullptr) const override;

    DocumentMetadata metadata(const std::vector<std::string>& keys, std::string* = nullptr) const override;

  protected:
    bool writeExport(sys::FileDescriptor, const model::ExportOptions&, std::string* error,
                     const ExportProgressCallback&) override
    {
        return fail(error, "export is not supported for DjVu documents");
    }

  private:
    struct ReleaseDocument {
        void operator()(ddjvu_document_t* document) const noexcept { ddjvu_document_release(document); }
    };

    struct ReleaseExpression {
        ddjvu_document_t* document;
        void operator()(miniexp_t expression) const noexcept { ddjvu_miniexp_release(document, expression); }
    };

    using Expression = std::unique_ptr<miniexp_s, ReleaseExpression>;
    using Context = std::unique_ptr<ddjvu_context_t, decltype(&ddjvu_context_release)>;
    using Format = std::unique_ptr<ddjvu_format_t, decltype(&ddjvu_format_release)>;
    using Deadline = std::chrono::steady_clock::time_point;
    static constexpr auto DecodeTimeout = std::chrono::seconds(10);

    bool processMessages(std::string* error) const;
    bool waitStep(Deadline deadline, std::string* error) const;
    bool waitJob(ddjvu_job_t* job, fz_cookie* cookie, std::string* error) const;
    bool loadPageInfo(int page, ddjvu_pageinfo_t& info, std::string* error) const;

    template <typename Read> Expression readExpression(Read read, const char* failure, std::string* error) const
    {
        const auto deadline = std::chrono::steady_clock::now() + DecodeTimeout;
        bool success = true;
        auto value = read();
        while (value == miniexp_dummy) {
            success = waitStep(deadline, error) && success;
            value = read();
        }
        const ReleaseExpression release{m_document.get()};
        const bool failed = miniexp_symbolp(value);
        Expression owned(failed ? nullptr : value, release);
        if (!processMessages(error) || !success)
            return Expression(nullptr, release);
        // DjVuLibre uses symbols for failed/stopped and nil for absent data.
        if (failed)
            fail(error, failure);
        return owned;
    }

    ResolvedLink resolvePageLink(const std::string& uri, int sourcePage, std::string* error) const;
    bool loadPageNames(std::string* error) const;
    mutable std::map<std::string, int, std::less<>> m_pageNames;
    mutable bool m_pageNamesLoaded = false;
    Context m_context{nullptr, ddjvu_context_release};
    std::unique_ptr<ddjvu_document_t, ReleaseDocument> m_document;
    Format m_format{nullptr, ddjvu_format_release};
    int m_pageCount = 0;
    DocumentSettings m_settings;
};

} // namespace paperbox::worker::engine
