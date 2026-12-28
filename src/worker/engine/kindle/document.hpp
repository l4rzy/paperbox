// SPDX-FileCopyrightText: 2026 l4rzy <me@23ro.org>
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef PAPERBOX_WORKER_ENGINE_KINDLE_DOCUMENT_HPP
#define PAPERBOX_WORKER_ENGINE_KINDLE_DOCUMENT_HPP

#include "engine/epub/document.hpp"
#include "sys/sys.hpp"

namespace paperbox::worker::engine {

class KindleDocument final : public EpubDocument {
public:
    [[nodiscard]] ::paperbox::model::DocumentType type() const noexcept override
    {
        return ::paperbox::model::DocumentType::Kindle;
    }

    using EpubDocument::EpubDocument;

    [[nodiscard]] bool openFd(int fd, std::string displayName, std::string* error = nullptr) override;
    void close() noexcept override;

    [[nodiscard]] DocumentMetadata metadata(const std::vector<std::string>& keys,
                                            std::string* error = nullptr) const override;

protected:
    [[nodiscard]] bool writeExport(sys::FileDescriptor output,
                                   const ::paperbox::model::ExportOptions& options,
                                   std::string* error,
                                   const ExportProgressCallback& progress) override;

private:
    sys::FileDescriptor m_epub;
};

} // namespace paperbox::worker::engine

#endif // PAPERBOX_WORKER_ENGINE_KINDLE_DOCUMENT_HPP
