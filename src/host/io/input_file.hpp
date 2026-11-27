// SPDX-FileCopyrightText: 2026 l4rzy <me@23ro.org>
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef PAPERBOX_INPUT_FILE_HPP
#define PAPERBOX_INPUT_FILE_HPP

#include <cstddef>
#include <filesystem>
#include <memory>
#include <optional>
#include <paperbox/file_descriptor.hpp>
#include <span>
#include <string>

namespace paperbox {

namespace host::detail {

struct FileStorage;

}

/// Pins an opened regular file. Staged input is removed on destruction or replacement.
class InputFile {
  public:
    ~InputFile();
    InputFile(InputFile&&) noexcept;
    InputFile& operator=(InputFile&&) noexcept;
    InputFile(const InputFile&) = delete;
    InputFile& operator=(const InputFile&) = delete;

    static std::optional<InputFile> open(const std::filesystem::path& path, std::string* error = nullptr);
    // Acquire an independent regular-file reader without changing the borrowed
    // descriptor's flags or offset. Failure leaves the descriptor untouched.
    static std::optional<InputFile> borrow(int fd, std::string* error = nullptr);
    static std::optional<InputFile> stage(std::span<const std::byte> bytes, const std::filesystem::path& directory,
                                          std::string* error = nullptr);
    /// Borrowed descriptor; sending it over IPC does not transfer this ownership.
    [[nodiscard]] int descriptor() const noexcept;

    [[nodiscard]] const std::filesystem::path& path() const noexcept;

    /// Independent read-only open description, even after pathname replacement/unlink.
    [[nodiscard]] FileDescriptor openReader(std::string* error = nullptr) const;

  private:
    InputFile();
    std::unique_ptr<::paperbox::host::detail::FileStorage> m_storage;
    std::filesystem::path m_path;
};

} // namespace paperbox

#endif
