#pragma once
#include "engine/document_base.hpp"

inline bool exportWithReferences(paperbox::worker::engine::DocumentBase& document,
                                 int fd,
                                 const std::vector<int>& pages,
                                 std::string* error,
                                 const paperbox::worker::engine::DocumentBase::ExportProgressCallback& progress = { })
{
    return document.exportFd(
        fd, { "pdf", paperbox::model::ExportProfileId::WithReferences, pages, 0 }, false, error, progress);
}

inline bool saveDocument(paperbox::worker::engine::DocumentBase& document, int fd, std::string* error = nullptr)
{
    return document.exportFd(fd, { "pdf", paperbox::model::ExportProfileId::Native, { }, 0 }, false, error);
}

inline bool printDocument(paperbox::worker::engine::DocumentBase& document,
                          int fd,
                          const std::vector<int>& pages,
                          std::string* error = nullptr)
{
    return document.exportFd(fd, { "pdf", paperbox::model::ExportProfileId::Print, pages, 0 }, false, error);
}

inline bool flattenDocument(paperbox::worker::engine::DocumentBase& document,
                            int fd,
                            const std::vector<int>& pages,
                            std::string* error = nullptr)
{
    return document.exportFd(fd, { "pdf", paperbox::model::ExportProfileId::Flattened, pages, 0 }, false, error);
}

inline bool exportConverted(paperbox::worker::engine::DocumentBase& document,
                            int fd,
                            const char* format,
                            std::string* error = nullptr,
                            const paperbox::worker::engine::DocumentBase::ExportProgressCallback& progress = { })
{
    return document.exportFd(
        fd, { format, paperbox::model::ExportProfileId::Converted, { }, 0 }, false, error, progress);
}
