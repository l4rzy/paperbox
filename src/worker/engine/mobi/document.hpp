// SPDX-FileCopyrightText: 2026 l4rzy <me@23ro.org>
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef PAPERBOX_WORKER_ENGINE_MOBI_DOCUMENT_HPP
#define PAPERBOX_WORKER_ENGINE_MOBI_DOCUMENT_HPP

#include "engine/epub/document.hpp"

namespace paperbox::worker::engine {

// Legacy MOBI uses MuPDF's HTML reflow engine and the existing EPUB settings.
class MobiDocument final : public EpubDocument {
  public:
    [[nodiscard]] ::paperbox::model::DocumentType type() const noexcept override
    {
        return ::paperbox::model::DocumentType::Mobi;
    }

    using EpubDocument::EpubDocument;

    [[nodiscard]] bool openFd(int fd, std::string displayName, std::string* error = nullptr) override;
    [[nodiscard]] DocumentMetadata metadata(const std::vector<std::string>& keys,
                                            std::string* error = nullptr) const override;
};

} // namespace paperbox::worker::engine

#endif // PAPERBOX_WORKER_ENGINE_MOBI_DOCUMENT_HPP
