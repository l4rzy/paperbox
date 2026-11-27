// SPDX-FileCopyrightText: 2026 l4rzy <me@23ro.org>
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once
#include "host/io/input_file.hpp"
namespace paperbox::host {

inline constexpr char OutputStagingPrefix[] = ".paperbox-worker-";

/// Same-directory output staging; destruction discards all unpublished bytes.
class OutputFile {
  public:
    ~OutputFile();
    OutputFile(OutputFile&&) noexcept;
    OutputFile& operator=(OutputFile&&) noexcept;
    OutputFile(const OutputFile&) = delete;
    OutputFile& operator=(const OutputFile&) = delete;

    static std::optional<OutputFile> create(const std::filesystem::path& target, std::string* error = nullptr);
    /// Borrowed descriptor, valid until this output is destroyed or replaced.
    [[nodiscard]] int descriptor() const noexcept;
    [[nodiscard]] const std::filesystem::path& stagedPath() const noexcept;
    /// Unbuffered host-side writes for cache storage; worker outputs use the FD.
    bool write(std::span<const std::byte> bytes, std::string* error = nullptr);
    /// Call only after worker success. Writes are unbuffered; fsync precedes rename.
    /// Failure preserves cleanup ownership and the previous destination.
    bool commit(std::string* error = nullptr);

  private:
    OutputFile();
    std::unique_ptr<::paperbox::host::detail::FileStorage> m_storage;
    std::filesystem::path m_target;
};

} // namespace paperbox::host
