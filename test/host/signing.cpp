// SPDX-FileCopyrightText: 2026 l4rzy <me@23ro.org>
// SPDX-License-Identifier: GPL-3.0-or-later
#include "host/signing/signing.hpp"
#include "internal/protocol/types.hpp"

#include <cstdio>
#include <memory>
#include <stdexcept>
#include <thread>

#define CHECK(condition)                                                                                               \
    do {                                                                                                               \
        if (!(condition)) {                                                                                            \
            std::fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #condition);                                       \
            return false;                                                                                              \
        }                                                                                                              \
    } while (false)

namespace {

using namespace paperbox;
using Clock = std::chrono::steady_clock;

bool validatesSigningCallbacks()
{
    enum class Scenario {
        Success,
        Missing,
        Failure,
        Throws,
        NonStandardException,
        Idle,
        WrongRequest,
        WrongCertificate,
        Consumed,
        Reset,
        Expired,
        Overrun
    };
    for (const auto scenario : { Scenario::Success,
                                 Scenario::Missing,
                                 Scenario::Failure,
                                 Scenario::Throws,
                                 Scenario::NonStandardException,
                                 Scenario::Idle,
                                 Scenario::WrongRequest,
                                 Scenario::WrongCertificate,
                                 Scenario::Consumed,
                                 Scenario::Reset,
                                 Scenario::Expired,
                                 Scenario::Overrun }) {
        ::paperbox::host::SigningAuthorization authorization { 42, "selected" };
        ::paperbox::internal::protocol::SignInput input { 42, "request-nonce", { "selected", { 1, 2, 3 } } };
        auto deadline = Clock::now() + std::chrono::minutes(1);
        int calls = 0;
        bool receivedInput = false;
        ::paperbox::SigningProvider provider =
            [&](const ::paperbox::model::SigningInput& value) -> ::paperbox::CmsResult {
            ++calls;
            receivedInput = value.certificateNickname == "selected" && value.digest == input.input.digest;
            if (scenario == Scenario::Throws)
                throw std::runtime_error("private credential material");
            if (scenario == Scenario::NonStandardException)
                throw 42;
            if (scenario == Scenario::Overrun)
                std::this_thread::sleep_until(deadline + std::chrono::milliseconds(1));
            return { scenario == Scenario::Failure ? ::paperbox::model::SigningResult::BadPassphrase
                                                   : ::paperbox::model::SigningResult::Success,
                     scenario == Scenario::Failure ? "provider rejected credentials" : "",
                     { 4, 5, 6 } };
        };
        switch (scenario) {
        case Scenario::Missing:
            provider = { };
            break;
        case Scenario::Idle:
            authorization.requestId = 0;
            break;
        case Scenario::WrongRequest:
            input.jobId = 43;
            break;
        case Scenario::WrongCertificate:
            input.input.certificateNickname = "other";
            break;
        case Scenario::Consumed:
            CHECK(authorization.accept(input));
            break;
        case Scenario::Reset:
            authorization = { };
            break;
        case Scenario::Expired:
            deadline = Clock::now() - std::chrono::seconds(1);
            break;
        case Scenario::Overrun:
            deadline = Clock::now() + std::chrono::milliseconds(20);
            break;
        default:
            break;
        }
        std::string error;
        const auto reply = ::paperbox::host::createSignReply(authorization, input, provider, deadline, &error);
        const bool rejected = scenario == Scenario::Idle || scenario == Scenario::WrongRequest
            || scenario == Scenario::WrongCertificate || scenario == Scenario::Consumed || scenario == Scenario::Reset
            || scenario == Scenario::Expired || scenario == Scenario::Overrun;
        CHECK(bool(reply) != rejected);
        CHECK(error.empty() != rejected);
        if (rejected) {
            CHECK(calls == 0 || (scenario == Scenario::Overrun && calls == 1));
            continue;
        }
        CHECK(authorization.consumed);
        CHECK(reply->jobId == 42 && reply->nonce == "request-nonce");
        CHECK(calls == (scenario == Scenario::Missing ? 0 : 1));
        CHECK(calls == 0 || receivedInput);
        if (scenario == Scenario::Success) {
            CHECK(reply->outcome.result == ::paperbox::model::SigningResult::Success);
            CHECK(reply->outcome.cms == std::vector<std::uint8_t>({ 4, 5, 6 }));
        } else {
            CHECK(reply->outcome.cms.empty());
            CHECK(reply->outcome.result
                  == (scenario == Scenario::Failure ? ::paperbox::model::SigningResult::BadPassphrase
                                                    : ::paperbox::model::SigningResult::GenericError));
            CHECK(reply->outcome.details.find("private credential material") == std::string::npos);
        }
        // Every authorized attempt, including provider failure, is single-use.
        CHECK(
            !::paperbox::host::createSignReply(authorization, input, provider, Clock::now() + std::chrono::seconds(1)));
        CHECK(calls == (scenario == Scenario::Missing ? 0 : 1));
    }
    return true;
}

bool failedAuthorizationDoesNotConsumeTheRequest()
{
    ::paperbox::host::SigningAuthorization authorization { 7, "certificate" };
    ::paperbox::internal::protocol::SignInput input { 8, "nonce", { "certificate", { } } };
    CHECK(!authorization.accept(input) && !authorization.consumed);
    input.jobId = 7;
    input.input.certificateNickname = "wrong";
    CHECK(!authorization.accept(input) && !authorization.consumed);
    input.input.certificateNickname = "certificate";
    CHECK(authorization.accept(input));
    CHECK(!authorization.accept(input));
    return true;
}

bool providerIsOwnedThroughTheCallback()
{
    bool destroyed = false;

    struct Lifetime {
        bool& destroyed;

        ~Lifetime() { destroyed = true; }
    };

    auto state = std::make_shared<Lifetime>(destroyed);
    ::paperbox::SigningProvider provider;
    bool aliveDuringCallback = false;
    provider = [state, &provider, &destroyed, &aliveDuringCallback](const ::paperbox::model::SigningInput&) {
        provider = { };
        aliveDuringCallback = state && !destroyed;
        return ::paperbox::CmsResult { ::paperbox::model::SigningResult::Success, { }, { 1 } };
    };
    state.reset();
    ::paperbox::host::SigningAuthorization authorization { 7, "certificate" };
    const auto reply = ::paperbox::host::createSignReply(
        authorization, { 7, "nonce", { "certificate", { } } }, provider, Clock::now() + std::chrono::seconds(1));
    CHECK(reply && aliveDuringCallback && destroyed && !provider);
    return true;
}

} // namespace

int main()
{
    return validatesSigningCallbacks() && failedAuthorizationDoesNotConsumeTheRequest()
            && providerIsOwnedThroughTheCallback()
        ? 0
        : 1;
}
