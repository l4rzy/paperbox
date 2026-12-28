// SPDX-FileCopyrightText: 2026 l4rzy <me@23ro.org>
// SPDX-License-Identifier: GPL-3.0-or-later

#include "internal/logging/logging.hpp"
#include <nss.h>
#include <ocsp.h>
#include <paperbox/nss.hpp>
#include <paperbox/nss/database.hpp>
#include <paperbox/nss/handles.hpp>
#include <prerror.h>

namespace paperbox::nss {
namespace {

Runtime runtime;

RuntimeMode recordRuntime(RuntimeMode mode, const std::string& database = { })
{
    CERT_SetUsePKIXForValidation(PR_TRUE);
    if (CERT_SetOCSPFailureMode(ocspMode_FailureIsNotAVerificationFailure) != SECSuccess) {
        PAPERBOX_LOG(critical, "paperbox::nss", "Unable to configure NSS OCSP soft-fail policy");
        return RuntimeMode::Unavailable;
    }
    runtime = { mode, database };
    return mode;
}

void initializeInternalToken()
{
    NssSlot slot(PK11_GetInternalKeySlot());
    if (!slot) {
        PAPERBOX_LOG(warning, "paperbox::nss", "Unable to access the NSS internal key slot");
        return;
    }
    if (PK11_NeedUserInit(slot.get()) && PK11_InitPin(slot.get(), "", "") != SECSuccess) {
        PAPERBOX_LOG(warning,
                     "paperbox::nss",
                     "Unable to initialize the NSS internal key slot: " + nssErrorMessage(PR_GetError()));
    }
}

} // namespace

std::mutex& nssMutex()
{
    static std::mutex mutex;
    return mutex;
}

std::string nssErrorMessage(PRErrorCode error)
{
    const char* name = PR_ErrorToName(error);
    return std::string("NSS operation failed: ") + (name ? name : "unknown error") + " (" + std::to_string(error) + ")";
}

RuntimeMode initializeNss(const std::string& database)
{
    if (database.contains('\0'))
        return RuntimeMode::Unavailable;
    const std::lock_guard lock(nssMutex());
    if (NSS_IsInitialized())
        return database.empty() || database == runtime.database ? runtime.mode : RuntimeMode::Unavailable;

    runtime = { };
    if (!database.empty()) {
        if (NSS_InitReadWrite(database.c_str()) == SECSuccess) {
            initializeInternalToken();
            return recordRuntime(RuntimeMode::ReadWrite, database);
        }
        const auto readWriteError = PR_GetError();
        if (NSS_Init(database.c_str()) == SECSuccess)
            return recordRuntime(RuntimeMode::ReadOnly, database);
        PAPERBOX_LOG(warning,
                     "paperbox::nss",
                     "Error initializing NSS database at " + database + ": " + nssErrorMessage(readWriteError) + " / "
                         + nssErrorMessage(PR_GetError()));
    }
    if (NSS_NoDB_Init(nullptr) == SECSuccess)
        return recordRuntime(RuntimeMode::NoDb);
    PAPERBOX_LOG(critical, "paperbox::nss", "Failed to initialize NSS in NoDB mode");
    return RuntimeMode::Unavailable;
}

Runtime activeRuntime()
{
    const std::lock_guard lock(nssMutex());
    return NSS_IsInitialized() ? runtime : Runtime { };
}

} // namespace paperbox::nss
