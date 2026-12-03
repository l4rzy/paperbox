// SPDX-FileCopyrightText: 2026 l4rzy <me@23ro.org>
// SPDX-License-Identifier: GPL-3.0-or-later

#include "engine/document_factory.hpp"

#ifdef PAPERBOX_HAVE_DJVU
#include "engine/djvu/document.hpp"
#endif
#include "engine/epub/document.hpp"
#include "engine/kindle/document.hpp"
#include "engine/mobi/document.hpp"
#include "engine/pdf/document.hpp"
#include "engine/xps/document.hpp"

namespace paperbox::worker::engine {

std::unique_ptr<DocumentBase> createDocument(::paperbox::model::DocumentType type, std::size_t storeSize)
{
    switch (type) {
#ifdef PAPERBOX_HAVE_DJVU
    case ::paperbox::model::DocumentType::Djvu:
        return std::make_unique<DjvuDocument>();
#endif
    case ::paperbox::model::DocumentType::Pdf:
        return std::make_unique<PdfDocument>(storeSize);
    case ::paperbox::model::DocumentType::Epub:
        return std::make_unique<EpubDocument>(storeSize);
    case ::paperbox::model::DocumentType::Mobi:
        return std::make_unique<MobiDocument>(storeSize);
    case ::paperbox::model::DocumentType::Kindle:
        return std::make_unique<KindleDocument>(storeSize);
    case ::paperbox::model::DocumentType::Xps:
        return std::make_unique<XpsDocument>(storeSize);
    default:
        return nullptr;
    }
}

} // namespace paperbox::worker::engine
