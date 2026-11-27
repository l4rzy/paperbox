// SPDX-FileCopyrightText: 2026 l4rzy <me@23ro.org>
// SPDX-License-Identifier: GPL-3.0-or-later

#include "engine/document_base.hpp"

#include "engine/export/formats.hpp"
#include "sys/sys.hpp"
#include <unistd.h>
#include <utility>

namespace paperbox::worker::engine {

using namespace paperbox::model;

// =============================================================================
// Error Handling Helpers
// =============================================================================

bool DocumentBase::fail(std::string* error, const char* message)
{
    if (error)
        *error = message ? message : "operation not supported for this document type";
    return false;
}

bool DocumentBase::fail(std::string* error, std::string_view message)
{
    if (error)
        *error = message.empty() ? std::string("operation not supported for this document type") : std::string(message);
    return false;
}

// =============================================================================
// Default Implementations for Format-Specific Operations
// =============================================================================

std::vector<::paperbox::model::LayerEntry> DocumentBase::layers(std::string*) const { return {}; }

bool DocumentBase::setLayer(std::int32_t, bool, std::string* error)
{
    return fail(error, "layers are not supported for this document type");
}

bool DocumentBase::addAnnotation(int, const Annotation&, std::int32_t*, std::string* error)
{
    return fail(error, "annotations are not supported for this document type");
}

bool DocumentBase::modifyAnnotation(int, std::int32_t, const Annotation&, bool, std::string* error)
{
    return fail(error, "annotations are not supported for this document type");
}

bool DocumentBase::removeAnnotation(int, std::int32_t, std::string* error)
{
    return fail(error, "annotations are not supported for this document type");
}

std::vector<OutputFormatInfo> DocumentBase::outputFormats() const
{
    return isOpen() && !isLocked() ? outputFormatsFor(type()) : std::vector<OutputFormatInfo>{};
}

bool DocumentBase::exportFd(int fd, const ExportOptions& options, bool asynchronous, std::string* error,
                            const ExportProgressCallback& progress)
{
    sys::FileDescriptor output(fd);
    const auto formats = outputFormats();
    if (!output)
        return fail(error, "invalid output descriptor");
    if (!findExportProfile(formats, options, asynchronous, pageCount(), error))
        return false;
    return writeExport(std::move(output), options, error, progress);
}

bool DocumentBase::signFd(const ::paperbox::model::SignOptions&, CmsCallback, int outputFd, SigningResult*,
                          std::string* error)
{
    if (outputFd >= 0)
        ::close(outputFd);
    return fail(error, "signing is not supported for this document type");
}

bool DocumentBase::updateFormField(int, std::int32_t, const ::paperbox::model::FormValue&, std::vector<FieldMutation>*,
                                   std::string* error)
{
    return fail(error, "form field editing is not supported for this document type");
}

bool DocumentBase::resetForm(int, std::int32_t, std::vector<FieldMutation>*, std::string* error)
{
    return fail(error, "form reset is not supported for this document type");
}

bool DocumentBase::clickFormButton(int, std::int32_t, std::vector<FieldMutation>*, std::string* error)
{
    return fail(error, "form button clicks are not supported for this document type");
}

std::vector<Font> DocumentBase::fonts(const std::vector<int>&, std::string*) const { return {}; }

std::vector<EmbeddedFile> DocumentBase::embeddedFiles(std::size_t, std::size_t, bool*, std::string*) const
{
    return {};
}

} // namespace paperbox::worker::engine
