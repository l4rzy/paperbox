// SPDX-License-Identifier: GPL-3.0-or-later
#include "engine/export/formats.hpp"
#include "internal/protocol/ipc_debug.hpp"
#include "internal/protocol/types.hpp"
#include "internal/protocol/zpp_codec.hpp"
#include "internal/transport/common.hpp"
#include <array>
#include <iostream>
#include <string_view>
#include <type_traits>

#define CHECK(condition)                                                                                               \
    do {                                                                                                               \
        if (!(condition)) {                                                                                            \
            std::cerr << __LINE__ << ": " #condition "\n";                                                             \
            return 1;                                                                                                  \
        }                                                                                                              \
    } while (false)

int main()
{
    using namespace paperbox::model;
    using namespace ::paperbox::internal::protocol;
    using paperbox::worker::engine::outputFormatsFor;
    namespace Codec = paperbox::internal::ipc::zpp_codec;

    // Pin the fixed little-endian schema and payload variant indices.
    struct WireCase {
        std::variant<RequestMessage, ResponseMessage, NotificationMessage> message;
        std::string_view hex;
    };

    PingResponse compatibility;
    compatibility.compat = "phase-1";
    compatibility.pid = 42;
    compatibility.engineVersion = "test";
    SignatureAppearance appearance;
    appearance.signingEpochSeconds = 123;
    appearance.signingDisplayDate = "date";
    appearance.emblemImage = { 1, 2 };
    const OutputFormatsResponse printFormats { { { "pdf",
                                                   "application/pdf",
                                                   { "pdf" },
                                                   { { .id = ExportProfileId::Print,
                                                       .representation = ExportRepresentation::Vector,
                                                       .supportedFlags = 1 } } } } };
    const std::array wireCases {
        WireCase { RequestMessage { 17, PingRequest { "phase-1" } },
                   "4343554d16000000011100000000000000000700000070686173652d31" },
        // Export bodies match upstream, with Paperbox's envelope revision and variant tags.
        WireCase {
            RequestMessage {
                18,
                ExportRequest { { 7 }, { 8 }, { "pdf", ExportProfileId::SourceWithReferences, { 2, 0 }, 8 }, true } },
            "4343554d16000000011200000000000000120700000000000000080000000000000003000000706466"
            "050200000002000000000000000800000001" },
        WireCase { ResponseMessage { 19, printFormats, { } },
                   "4343554d160000000213000000000000000401000000030000007064660f0000006170706c69636174696f6e2f706466"
                   "010000000300000070646601000000020100010000000001000000" },
        WireCase { ResponseMessage { 17, compatibility, { } },
                   "4343554d160000000211000000000000000c0700000070686173652d312a00000000000000000000"
                   "0000000000000000000000000004000000746573740000" },
        WireCase { NotificationMessage { paperbox::signal::OcrDoneEvent { 31, 2 } },
                   "4343554d1600000003001f0000000000000002000000" },
        WireCase {
            NotificationMessage { paperbox::signal::ExportProgressEvent { 42, 4, 8, ExportPhase::CreatingPages, { } } },
            "4343554d1600000003032a0000000000000004000000080000000000000000" },
        // Captured with the revision 22 codec before consolidating the signing payloads.
        WireCase { RequestMessage {
                       41, SignRequest { { 7 }, { 2, { 0.25, 0.5, 0.75, 1.0 }, "cert", "name", 45, appearance } } },
                   "4343554d1600000001290000000000000013070000000000000002000000000000000000d03f000000000000e03f"
                   "000000000000e83f000000000000f03f0400000063657274040000006e616d652d0000007f00000000000000007b"
                   "0000000000000004000000646174650000000000020000000102" },
        WireCase { NotificationMessage { SignInput { 41, "nonce", { "cert", { 1, 2, 255 } } } },
                   "4343554d1600000003022900000000000000050000006e6f6e636504000000636572740102ff0000000000000000"
                   "000000000000000000000000000000000000000000" },
        WireCase {
            RequestMessage { 42, SignReply { 41, "nonce", { SigningResult::Success, "details", { 0, 127, 255 } } } },
            "4343554d16000000012a00000000000000142900000000000000050000006e6f6e63650000000007000000646574"
            "61696c7303000000007fff" },
    };
    for (const auto& row : wireCases) {
        const auto encoded = std::visit([](const auto& message) { return Codec::encode(message); }, row.message);
        CHECK(encoded);
        constexpr std::string_view digits = "0123456789abcdef";
        std::string hex;
        for (auto byte : *encoded) {
            const auto value = std::to_integer<unsigned>(byte);
            hex += digits[value >> 4];
            hex += digits[value & 15];
        }
        CHECK(hex == row.hex);
        CHECK(std::visit(
            [&](const auto& message) {
                std::decay_t<decltype(message)> decoded;
                return Codec::decode(*encoded, &decoded) && Codec::encode(decoded) == encoded;
            },
            row.message));
    }
    std::string error;
    RequestMessage request {
        1, ExportRequest { { 1 }, { 2 }, { "pdf", ExportProfileId::SourceWithReferences, { 2, 0 }, 8 }, true }
    };
    auto encoded = Codec::encode(request, &error);
    CHECK(encoded);
    RequestMessage decoded;
    CHECK(Codec::decode(*encoded, &decoded, &error));
    const auto& exportRequest = std::get<ExportRequest>(decoded.payload);
    CHECK(exportRequest.options.pages == std::vector<std::int32_t>({ 2, 0 }));
    CHECK(exportRequest.options.profileId == ExportProfileId::SourceWithReferences && exportRequest.asynchronous);
    CHECK(exportRequest.output.transferId == 1 && exportRequest.input.transferId == 2);
    CHECK(exportRequest.options.flags == 8);
    CHECK(paperbox::internal::ipc::debug::request(decoded).find("profile=5") != std::string::npos);
    (*encoded)[4] = std::byte { 21 }; // Reject peers using the previous export schema.
    CHECK(!Codec::decode(*encoded, &decoded, &error));
    CHECK(std::get<ExportRequest>(decoded.payload).options.flags == 8); // unchanged on failure

    request.payload = OutputFormatsRequest { };
    encoded = Codec::encode(request, &error);
    CHECK(encoded);
    CHECK(Codec::decode(*encoded, &decoded, &error));
    CHECK(std::holds_alternative<OutputFormatsRequest>(decoded.payload));
    ResponseMessage response { 1, OutputFormatsResponse { outputFormatsFor(DocumentType::Kindle) }, { } };
    auto bytes = Codec::encode(response, &error);
    CHECK(bytes);
    ResponseMessage reply;
    CHECK(Codec::decode(*bytes, &reply, &error));
    const auto& formats = std::get<OutputFormatsResponse>(reply.payload).formats;
    CHECK(formats.size() == 4 && formats[1].id == "epub" && formats[2].id == "md" && formats[3].id == "html");
    CHECK(formats[0].profiles[2].id == ExportProfileId::SourceWithReferences);
    CHECK(formats[1].profiles[0].id == ExportProfileId::Converted);
    CHECK(formats[3].profiles[0].id == ExportProfileId::Converted);
    CHECK(formats[3].profiles[0].content == ExportContent::OriginalSource);
    CHECK(formats[0].profiles[2].asynchronous && !formats[0].profiles[2].synchronous);
    CHECK(formats[0].profiles[2].content == ExportContent::OriginalSource);
    for (const bool supported : { false, true }) {
        DocumentMetadata metadata;
        metadata.capabilities = { supported, supported, supported, supported };
        response.payload = MetadataResponse { metadata };
        bytes = Codec::encode(response, &error);
        CHECK(bytes);
        CHECK(Codec::decode(*bytes, &reply, &error));
        const auto& capabilities = std::get<MetadataResponse>(reply.payload).metadata.capabilities;
        CHECK(capabilities.saveChanges == supported && capabilities.editAnnotations == supported);
        CHECK(capabilities.sign == supported && capabilities.layers == supported);
    }
    PingResponse ping;
    ping.sandbox = { "freebsd",
                     "freebsd-profile.v1",
                     { { "freebsd.capsicum",
                         ProtectionCategory::Process,
                         ProtectionState::Enforced,
                         true,
                         "test-version",
                         "test diagnostic" } },
                     { "platform-specific diagnostic" } };
    response.payload = ping;
    bytes = Codec::encode(response, &error);
    CHECK(bytes);
    CHECK(Codec::decode(*bytes, &reply, &error));
    const auto& sandbox = std::get<PingResponse>(reply.payload).sandbox;
    CHECK(sandbox.platform == "freebsd" && sandbox.isFullyHardened());
    CHECK(sandbox.protections[0].version == "test-version");
    CHECK(sandbox.protections[0].diagnostic == "test diagnostic");
    CHECK(sandbox.diagnostics[0] == "platform-specific diagnostic");
    CHECK(paperbox::internal::ipc::debug::response(reply).find("freebsd.capsicum") != std::string::npos);
    return 0;
}
