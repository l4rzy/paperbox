// SPDX-FileCopyrightText: 2026 l4rzy <me@23ro.org>
// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef PAPERBOX_NSS_HPP
#define PAPERBOX_NSS_HPP

#include <paperbox/model/types.hpp>
#include <paperbox/signing_provider.hpp>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace paperbox {

class WorkerClient;

/// Optional NSS-backed certificate selection, signing, and verification.
namespace nss {

/// Access level of the process-wide NSS runtime.
enum class RuntimeMode { Unavailable, NoDb, ReadOnly, ReadWrite };

/// Current NSS runtime mode and the selected database path.
struct Runtime {
    /// Access level selected for the process-wide NSS runtime.
    RuntimeMode mode = RuntimeMode::Unavailable;
    /// Canonical database path, or empty when no database is selected.
    std::string database;
};

/// Selects the process-wide NSS database. Pass a canonical, scheme-qualified
/// path for an existing directory. Empty uses the active runtime or starts
/// NoDB mode. A conflicting selection returns Unavailable.
[[nodiscard]] RuntimeMode initializeNss(const std::string& database = { });
/// Reads the current mode and database without initializing NSS.
[[nodiscard]] Runtime activeRuntime();

/// Returns copies of certificates available for signing in the active writable database.
[[nodiscard]] std::vector<model::Certificate> signingCertificates();
/// Falls back to the subject DN or nickname when the certificate has no common name.
/// An empty result indicates the certificate is unavailable.
[[nodiscard]] std::string signingCertificateCommonName(const std::string& nickname);
/// Checks whether the supplied password can authenticate the certificate's signing key.
[[nodiscard]] bool checkSigningCertificatePassword(const std::string& nickname, std::string_view password);

/// Creates the provider for WorkerClient::signToFile. The provider owns a
/// wipeable copy of the UTF-8 password. An active writable database is required.
[[nodiscard]] SigningProvider makeSigningProvider(std::string_view password);

/// Updates signed fields in the pages obtained by opening the active document.
/// Finish validation before replacing the document or publishing the page data.
/// Optional OCSP checks use NSS's soft-fail policy for unreachable responders.
void validateDocumentSignatures(const WorkerClient& client, std::span<model::PageInfo> pages, bool checkOcsp);

} // namespace nss
} // namespace paperbox
#endif
