// SPDX-FileCopyrightText: 2026 l4rzy <me@23ro.org>
// SPDX-License-Identifier: GPL-3.0-or-later

#include "internal/protocol/types.hpp"
#include <QFile>
#include <QScopeGuard>
#include <QTemporaryDir>
#include <QTest>

#include <array>
#include <atomic>
#include <cerrno>
#include <chrono>
#include <cstring>
#include <fcntl.h>
#include <memory>
#include <sstream>
#include <sys/mman.h>
#include <sys/socket.h>
#include <thread>
#include <unistd.h>
#include <utility>

#include "internal/model/validation_helpers.hpp"
#include "internal/protocol/compat.hpp"
#include "internal/protocol/ipc_debug.hpp"
#include "internal/protocol/limits.hpp"
#include "internal/protocol/zpp_codec.hpp"
#include "internal/transport/ctrl_channel.hpp"
#include "internal/transport/fd_channel.hpp"
#include "internal/transport/frame_buffer.hpp"

class TestTransport : public QObject {
    Q_OBJECT

private slots:

    void renderCancellationRoundTrip_data()
    {
        QTest::addColumn<quint64>("transfer");
        QTest::newRow("ordinary-render") << quint64(0);
        QTest::newRow("cancellable-render") << quint64(42);
    }

    void renderCancellationRoundTrip()
    {
        QFETCH(quint64, transfer);
        using namespace paperbox;
        std::string error;
        const auto bytes = ::paperbox::internal::ipc::zpp_codec::encode(
            ::paperbox::internal::protocol::RequestMessage {
                17, ::paperbox::internal::protocol::RenderRequest { 0, 100, 100, std::nullopt, transfer } },
            &error);
        QVERIFY2(bytes.has_value(), error.c_str());
        ::paperbox::internal::protocol::RequestMessage decoded;
        QVERIFY2(::paperbox::internal::ipc::zpp_codec::decode(*bytes, &decoded, &error), error.c_str());
        const auto* render = std::get_if<::paperbox::internal::protocol::RenderRequest>(&decoded.payload);
        QVERIFY(render);
        QCOMPARE(render->cancelTransferId, transfer);
        auto oldVersion = *bytes;
        oldVersion[4] = std::byte { 10 };
        QVERIFY(!::paperbox::internal::ipc::zpp_codec::decode(oldVersion, &decoded, &error));
    }

    void overprintSettingsRoundTrip_data()
    {
        QTest::addColumn<bool>("enabled");
        QTest::newRow("off") << false;
        QTest::newRow("on") << true;
    }

    void overprintSettingsRoundTrip()
    {
        QFETCH(bool, enabled);
        ::paperbox::internal::protocol::SettingsRequest payload;
        payload.settings.overprintSimulation = enabled;
        const ::paperbox::internal::protocol::RequestMessage request { 1, payload };
        std::string error;
        auto bytes = ::paperbox::internal::ipc::zpp_codec::encode(request, &error);
        QVERIFY2(bytes.has_value(), error.c_str());
        ::paperbox::internal::protocol::RequestMessage decoded;
        QVERIFY2(::paperbox::internal::ipc::zpp_codec::decode(*bytes, &decoded, &error), error.c_str());
        const auto* settings = std::get_if<::paperbox::internal::protocol::SettingsRequest>(&decoded.payload);
        QVERIFY(settings);
        QCOMPARE(settings->settings.overprintSimulation, enabled);
        // The little-endian version follows the four-byte wire magic.
        (*bytes)[4] = std::byte { 2 };
        QVERIFY(!::paperbox::internal::ipc::zpp_codec::decode(*bytes, &decoded, &error));
    }

    void layersRoundTrip()
    {
        using namespace ::paperbox;
        std::string error;
        for (const ::paperbox::internal::protocol::RequestPayload& payload :
             { ::paperbox::internal::protocol::RequestPayload { ::paperbox::internal::protocol::LayersRequest { } },
               ::paperbox::internal::protocol::RequestPayload { ::paperbox::model::SetLayerRequest { 7, 1, true } } }) {
            const auto bytes = ::paperbox::internal::ipc::zpp_codec::encode(
                ::paperbox::internal::protocol::RequestMessage { 1, payload }, &error);
            QVERIFY2(bytes.has_value(), error.c_str());
            ::paperbox::internal::protocol::RequestMessage decoded;
            QVERIFY2(::paperbox::internal::ipc::zpp_codec::decode(*bytes, &decoded, &error), error.c_str());
            QCOMPARE(decoded.payload.index(), payload.index());
            if (const auto* change = std::get_if<::paperbox::model::SetLayerRequest>(&decoded.payload)) {
                QCOMPARE(change->generation, std::uint64_t(7));
                QCOMPARE(change->id, 1);
                QVERIFY(change->selected);
            }
        }
        const ::paperbox::model::LayersResponse layers {
            7,
            { { 0, 0, "Group", ::paperbox::model::LayerType::Label, false, false },
              { 1, 1, "Layer", ::paperbox::model::LayerType::RadioButton, true, true } }
        };
        auto bytes = ::paperbox::internal::ipc::zpp_codec::encode(
            ::paperbox::internal::protocol::ResponseMessage { 1, layers, std::nullopt }, &error);
        QVERIFY2(bytes.has_value(), error.c_str());
        ::paperbox::internal::protocol::ResponseMessage decoded;
        QVERIFY2(::paperbox::internal::ipc::zpp_codec::decode(*bytes, &decoded, &error), error.c_str());
        const auto* result = std::get_if<::paperbox::model::LayersResponse>(&decoded.payload);
        QVERIFY(result);
        QCOMPARE(result->generation, layers.generation);
        QCOMPARE(result->entries.size(), std::size_t(2));
        const auto& entry = result->entries[1];
        QCOMPARE(entry.id, 1);
        QCOMPARE(entry.depth, 1);
        QCOMPARE(entry.name, std::string("Layer"));
        QCOMPARE(entry.type, ::paperbox::model::LayerType::RadioButton);
        QVERIFY(entry.selected);
        QVERIFY(entry.locked);
        (*bytes)[4] = std::byte { 3 };
        QVERIFY(!::paperbox::internal::ipc::zpp_codec::decode(*bytes, &decoded, &error));
    }

    void frameLayoutAndOverflowBoundaries()
    {
        QCOMPARE(sizeof(::paperbox::internal::ipc::FrameBufferHeader), size_t(64));
        QCOMPARE(uint64_t(sizeof(::paperbox::internal::ipc::FrameBufferHeader)) + 4, uint64_t(68));
        QVERIFY(uint64_t(sizeof(::paperbox::internal::ipc::FrameBufferHeader)) + uint64_t(4096) * (4096 * 4) > 64);
        QCOMPARE(uint64_t(sizeof(::paperbox::internal::ipc::FrameBufferHeader)) + uint64_t(UINT32_MAX) * UINT32_MAX,
                 uint64_t(64) + uint64_t(UINT32_MAX) * UINT32_MAX);
        ::paperbox::internal::ipc::FrameBufferHeader header {
            ::paperbox::internal::ipc::FRAME_SHM_MAGIC, ::paperbox::internal::ipc::FRAME_SHM_VERSION, 7, 2, 3, 8, 1, { }
        };
        QCOMPARE(header.magic, ::paperbox::internal::ipc::FRAME_SHM_MAGIC);
        QCOMPARE(static_cast<const char*>(::paperbox::internal::ipc::framePixelData(&header))
                     - reinterpret_cast<const char*>(&header),
                 ptrdiff_t(64));
        QVERIFY(::paperbox::internal::ipc::validateFrameHeader(
            &header, 2, 3, 8, 1, 7, uint64_t(sizeof(::paperbox::internal::ipc::FrameBufferHeader)) + uint64_t(3) * 8));
        QVERIFY(!::paperbox::internal::ipc::validateFrameHeader(
            &header, 2, 3, 8, 1, 8, uint64_t(sizeof(::paperbox::internal::ipc::FrameBufferHeader)) + uint64_t(3) * 8));
        QVERIFY(!::paperbox::internal::ipc::validateFrameHeader(
            &header, 3, 3, 8, 1, 7, uint64_t(sizeof(::paperbox::internal::ipc::FrameBufferHeader)) + uint64_t(3) * 8));
        QVERIFY(!::paperbox::internal::ipc::validateFrameHeader(
            &header, 2, 3, 3, 1, 7, uint64_t(sizeof(::paperbox::internal::ipc::FrameBufferHeader)) + uint64_t(3) * 3));
        const std::uint64_t maxDataBytes =
            ::paperbox::limit::MaxSharedFrameBytes - sizeof(::paperbox::internal::ipc::FrameBufferHeader);
        QCOMPARE(maxDataBytes + sizeof(::paperbox::internal::ipc::FrameBufferHeader),
                 std::uint64_t(::paperbox::limit::MaxSharedFrameBytes));
        const std::uint32_t maxWidth = static_cast<std::uint32_t>(maxDataBytes / 4U);
        ::paperbox::internal::ipc::FrameBufferHeader maximumHeader { ::paperbox::internal::ipc::FRAME_SHM_MAGIC,
                                                                     ::paperbox::internal::ipc::FRAME_SHM_VERSION,
                                                                     9,
                                                                     maxWidth,
                                                                     1,
                                                                     maxWidth * 4U,
                                                                     1,
                                                                     { } };
        QVERIFY(::paperbox::internal::ipc::validateFrameHeader(
            &maximumHeader, maxWidth, 1, maxWidth * 4U, 1, 9, ::paperbox::limit::MaxSharedFrameBytes));
        QVERIFY(
            !::paperbox::internal::ipc::validateFrameHeader(&maximumHeader,
                                                            maxWidth,
                                                            1,
                                                            maxWidth * 4U,
                                                            1,
                                                            9,
                                                            std::uint64_t(::paperbox::limit::MaxSharedFrameBytes) + 1));
        // A mapping smaller than the header itself must be rejected without
        // reading the header fields beyond the mapped region.
        QVERIFY(!::paperbox::internal::ipc::validateFrameHeader(
            &header, 2, 3, 8, 1, 7, uint64_t(sizeof(::paperbox::internal::ipc::FrameBufferHeader)) - 1));

        const std::array<std::pair<std::uint64_t, bool>, 4> mappingSizes {
            std::pair { uint64_t(sizeof(::paperbox::internal::ipc::FrameBufferHeader)) - 1, false },
            std::pair { uint64_t(sizeof(::paperbox::internal::ipc::FrameBufferHeader)), true },
            std::pair { uint64_t(::paperbox::limit::MaxSharedFrameBytes), true },
            std::pair { uint64_t(::paperbox::limit::MaxSharedFrameBytes) + 1, false },
        };
        for (const auto& [size, valid] : mappingSizes)
            QCOMPARE(::paperbox::internal::ipc::checkedFrameMappingSize(size).has_value(), valid);
    }

    void framedZppRoundTripAndMalformedLengths()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString name = dir.filePath(QStringLiteral("control.sock"));
        ::paperbox::internal::ipc::CtrlChannel server;
        std::string error;
        QVERIFY2(server.listen(QFile::encodeName(name).toStdString(), &error), error.c_str());
        ::paperbox::internal::protocol::RequestMessage request;
        bool requestDecoded = false;
        std::jthread acceptThread([&] {
            std::string peerError;
            auto peer = server.accept(::getpid(), 1000, &peerError);
            if (!peer.valid())
                return;
            std::vector<std::byte> frame;
            if (!::paperbox::internal::ipc::readFrame(peer, &frame, 1000, &peerError))
                return;
            requestDecoded = ::paperbox::internal::ipc::zpp_codec::decode(frame, &request, &peerError);
            const ::paperbox::internal::protocol::ResponseMessage response {
                9,
                ::paperbox::internal::protocol::PingResponse {
                    std::string(::paperbox::internal::ipc::COMPAT), ::getpid(), { }, { } },
                std::nullopt
            };
            const auto encoded = ::paperbox::internal::ipc::zpp_codec::encode(response, &peerError);
            if (encoded)
                ::paperbox::internal::ipc::writeFrame(peer, *encoded, 1000, &peerError);
        });
        ::paperbox::internal::ipc::CtrlChannel client;
        QVERIFY(client.connect(QFile::encodeName(name).toStdString(), ::getpid(), &error));
        const ::paperbox::internal::protocol::RequestMessage requestMessage {
            9, ::paperbox::internal::protocol::PingRequest { std::string(::paperbox::internal::ipc::COMPAT) }
        };
        const auto encoded = ::paperbox::internal::ipc::zpp_codec::encode(requestMessage, &error);
        QVERIFY(encoded);
        QVERIFY(::paperbox::internal::ipc::writeFrame(client, *encoded, 1000, &error));
        std::vector<std::byte> response;
        QVERIFY(::paperbox::internal::ipc::readFrame(client, &response, 1000, &error));
        acceptThread.join();
        QVERIFY(requestDecoded);
        QCOMPARE(request.id, std::uint64_t(9));
        QVERIFY(std::holds_alternative<::paperbox::internal::protocol::PingRequest>(request.payload));
        ::paperbox::internal::protocol::ResponseMessage decodedResponse;
        QVERIFY(::paperbox::internal::ipc::zpp_codec::decode(response, &decodedResponse, &error));
        QCOMPARE(decodedResponse.id, std::uint64_t(9));
        QVERIFY(std::holds_alternative<::paperbox::internal::protocol::PingResponse>(decodedResponse.payload));

        // The native writer rejects an oversized control message before narrowing its
        // length to the 32-bit control-plane header.
        const std::vector<std::byte> oversized(::paperbox::internal::protocol::limit::MaxControlMessageBytes + 1);
        QVERIFY(!::paperbox::internal::ipc::writeFrame(client, oversized, 1000, &error));
    }

    void movingListenerPreservesSocketPathOwnership()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const std::string path = QFile::encodeName(dir.filePath(QStringLiteral("control.sock"))).toStdString();
        ::paperbox::internal::ipc::CtrlChannel listener;
        std::string error;
        {
            ::paperbox::internal::ipc::CtrlChannel original;
            QVERIFY2(original.listen(path, &error), error.c_str());
            listener = std::move(original);
            QVERIFY(listener.valid());
            QVERIFY(!original.valid());
        }

        // Verify accept timeout on idle listener without connecting peer.
        // The budget only needs to prove non-blocking behavior, not
        // scheduling precision, so it stays well above CI jitter.
        ::paperbox::internal::ipc::IoResult timeoutResult = ::paperbox::internal::ipc::IoResult::Complete;
        auto timeoutPeer = listener.accept(::getpid(), 200, &error, &timeoutResult);
        QVERIFY(!timeoutPeer.valid());
        QCOMPARE(timeoutResult, ::paperbox::internal::ipc::IoResult::Timeout);

        // Verify successful connection and IoResult::Complete status
        ::paperbox::internal::ipc::CtrlChannel client;
        QVERIFY(client.connect(path, ::getpid(), &error));
        ::paperbox::internal::ipc::IoResult connectResult = ::paperbox::internal::ipc::IoResult::Timeout;
        auto peer = listener.accept(::getpid(), 1000, &error, &connectResult);
        QVERIFY(peer.valid());
        QCOMPARE(connectResult, ::paperbox::internal::ipc::IoResult::Complete);
    }

    void listenerRejectsInvalidPathsAndBindFailures()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const std::string directoryPath = QFile::encodeName(dir.path()).toStdString();

        ::paperbox::internal::ipc::CtrlChannel channel;
        std::string error;
        QVERIFY(!channel.listen({ }, &error));
        QVERIFY(error.find("invalid or too long") != std::string::npos);
        QVERIFY(!channel.valid());

        error.clear();
        QVERIFY(!channel.listen(directoryPath + std::string(108, 'x'), &error));
        QVERIFY(error.find("invalid or too long") != std::string::npos);
        QVERIFY(!channel.valid());

        const std::string existing = QFile::encodeName(dir.filePath(QStringLiteral("existing.sock"))).toStdString();
        QFile placeholder(QString::fromStdString(existing));
        QVERIFY(placeholder.open(QIODevice::WriteOnly));
        QCOMPARE(placeholder.write("occupied"), qint64(8));
        placeholder.close();
        error.clear();
        QVERIFY(!channel.listen(existing, &error));
        QVERIFY(!error.empty());
        QVERIFY(!channel.valid());

        error.clear();
        QVERIFY(!channel.listen(QFile::encodeName(dir.filePath(QStringLiteral("missing/control.sock"))).toStdString(),
                                &error));
        QVERIFY(!error.empty());
        QVERIFY(!channel.valid());
    }

    void connectorRejectsInvalidPathsAndWrongPeerIdentity()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const std::string path = QFile::encodeName(dir.filePath(QStringLiteral("control.sock"))).toStdString();
        ::paperbox::internal::ipc::CtrlChannel listener;
        std::string error;
        QVERIFY2(listener.listen(path, &error), error.c_str());

        ::paperbox::internal::ipc::CtrlChannel channel;
        error.clear();
        QVERIFY(!channel.connect({ }, ::getpid(), &error));
        QVERIFY(error.find("invalid or too long") != std::string::npos);
        QVERIFY(!channel.valid());

        error.clear();
        QVERIFY(!channel.connect(path + std::string(108, 'x'), ::getpid(), &error));
        QVERIFY(error.find("invalid or too long") != std::string::npos);
        QVERIFY(!channel.valid());

        error.clear();
        QVERIFY(!channel.connect(
            QFile::encodeName(dir.filePath(QStringLiteral("absent.sock"))).toStdString(), ::getpid(), &error));
        QVERIFY(!error.empty());
        QVERIFY(!channel.valid());

        // A program connecting to the right socket but authenticating an
        // unexpected peer PID must close its descriptor and fail closed.
        error.clear();
        QVERIFY(!channel.connect(path, ::getpid() + 1, &error));
        QVERIFY(error.find("peer identity") != std::string::npos);
        QVERIFY(!channel.valid());

        ::paperbox::internal::ipc::CtrlChannel peer;
        QVERIFY(peer.connect(path, ::getpid(), &error));
        auto accepted = listener.accept(::getpid(), 1000, &error);
        QVERIFY(accepted.valid());
    }

    void acceptRejectsMismatchedPeerAndContinuesUntilTimeout()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const std::string path = QFile::encodeName(dir.filePath(QStringLiteral("control.sock"))).toStdString();
        ::paperbox::internal::ipc::CtrlChannel listener;
        std::string error;
        QVERIFY2(listener.listen(path, &error), error.c_str());

        ::paperbox::internal::ipc::CtrlChannel rejectedClient;
        QVERIFY(rejectedClient.connect(path, ::getpid(), &error));
        ::paperbox::internal::ipc::CtrlChannel unused = listener.accept(::getpid() + 1, 20, &error);
        QVERIFY(!unused.valid());
        QVERIFY(unused.fd() == -1);

        // Rejecting a mismatched peer leaves the listener usable for a valid one.
        ::paperbox::internal::ipc::CtrlChannel validClient;
        QVERIFY(validClient.connect(path, ::getpid(), &error));
        auto accepted = listener.accept(::getpid(), 1000, &error);
        QVERIFY(accepted.valid());
        QVERIFY(accepted.fd() >= 0);
    }

    void writeFrameRejectsEmptyAndOversizedPayloadWithoutPoisoning()
    {
        int fds[2] { -1, -1 };
        QCOMPARE(::socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, fds), 0);
        ::paperbox::internal::ipc::CtrlChannel writer(fds[0]);
        std::string error;
        const std::span<const std::byte> empty;
        QVERIFY(!::paperbox::internal::ipc::writeFrame(writer, empty, 100, &error));
        QVERIFY(error.find("empty or too large") != std::string::npos);
        QVERIFY(writer.valid());

        error.clear();
        const std::vector<std::byte> oversized(::paperbox::internal::protocol::limit::MaxControlMessageBytes + 1);
        QVERIFY(!::paperbox::internal::ipc::writeFrame(writer, oversized, 100, &error));
        QVERIFY(error.find("empty or too large") != std::string::npos);
        QVERIFY(writer.valid());

        const std::array payload { std::byte { 0x5a } };
        QVERIFY(::paperbox::internal::ipc::writeFrame(writer, payload, 100, &error));
    }

    void readerRejectsInvalidDescriptorsAndPeerClosure()
    {
        std::string error;
        std::vector<std::byte> frame;
        ::paperbox::internal::ipc::CtrlChannel invalid(-1);
        QCOMPARE(::paperbox::internal::ipc::tryReadFrame(invalid, &frame, &error),
                 ::paperbox::internal::ipc::ReadStatus::Error);
        QVERIFY(error.find("not connected") != std::string::npos);

        int fds[2] { -1, -1 };
        QCOMPARE(::socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, fds), 0);
        ::paperbox::internal::ipc::CtrlChannel writer(fds[0]);
        ::paperbox::internal::ipc::CtrlChannel reader(fds[1]);
        writer.close();
        error.clear();
        QCOMPARE(::paperbox::internal::ipc::tryReadFrame(reader, &frame, &error),
                 ::paperbox::internal::ipc::ReadStatus::Closed);
        QVERIFY(!reader.valid());

        std::string closedError;
        QVERIFY(!::paperbox::internal::ipc::readFrame(reader, &frame, 10, &closedError));
        QVERIFY(closedError.find("not connected") != std::string::npos);
    }

    void readerTimesOutWithoutDataOrClosesOnPollError()
    {
        int fds[2] { -1, -1 };
        QCOMPARE(::socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, fds), 0);
        ::paperbox::internal::ipc::CtrlChannel writer(fds[0]);
        ::paperbox::internal::ipc::CtrlChannel reader(fds[1]);
        std::vector<std::byte> frame;
        std::string error;
        QVERIFY(!::paperbox::internal::ipc::readFrame(reader, &frame, 1, &error));
        QVERIFY(error.find("timed out") != std::string::npos);
        // A timeout with no bytes received leaves the stream synchronised and
        // reusable; a partial frame is the case that poisons and closes it.
        QVERIFY(reader.valid());

        // A descriptor number that is not open makes poll report POLLNVAL,
        // which must poison and close the channel rather than look like idle.
        ::paperbox::internal::ipc::CtrlChannel bogus(-1);
        error.clear();
        QCOMPARE(::paperbox::internal::ipc::tryReadFrame(bogus, &frame, &error),
                 ::paperbox::internal::ipc::ReadStatus::Error);
        QVERIFY(error.find("not connected") != std::string::npos);

        // Construct a channel around a closed descriptor so poll sees POLLNVAL.
        int bogusFd = ::dup(fds[0]);
        QVERIFY(bogusFd >= 0);
        QCOMPARE(::close(bogusFd), 0);
        ::paperbox::internal::ipc::CtrlChannel stale(bogusFd);
        error.clear();
        QCOMPARE(::paperbox::internal::ipc::tryReadFrame(stale, &frame, &error),
                 ::paperbox::internal::ipc::ReadStatus::Error);
        QVERIFY(error.find("invalid") != std::string::npos);
        QVERIFY(!stale.valid());
    }

    void nativeControlTransportRejectsMalformedAndTimedOutFrames()
    {
        int fds[2] { -1, -1 };
        QVERIFY(::socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, fds) == 0);
        ::paperbox::internal::ipc::CtrlChannel writer(fds[0]);
        ::paperbox::internal::ipc::CtrlChannel reader(fds[1]);
        std::string error;
        std::vector<std::byte> frame;

        // A zero-length frame is invalid even though its fixed-size header is
        // complete. This is distinct from a peer that sends no bytes at all.
        const std::array<std::byte, 4> zeroHeader { };
        QCOMPARE(::write(writer.fd(), zeroHeader.data(), zeroHeader.size()), ssize_t(zeroHeader.size()));
        QVERIFY(!::paperbox::internal::ipc::readFrame(reader, &frame, 100, &error));
        QVERIFY(error.find("invalid length") != std::string::npos);

        error.clear();
        QVERIFY(!::paperbox::internal::ipc::readFrame(reader, &frame, 10, &error));
        QVERIFY(error.find("not connected") != std::string::npos);
    }

    void controlFrameSupportsInfiniteWaitAndRejectsNullOutput()
    {
        int fds[2] { -1, -1 };
        QVERIFY(::socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, fds) == 0);
        ::paperbox::internal::ipc::CtrlChannel writer(fds[0]);
        ::paperbox::internal::ipc::CtrlChannel reader(fds[1]);
        std::string error;
        const std::array<std::byte, 5> encoded {
            std::byte(0), std::byte(0), std::byte(0), std::byte(1), std::byte(0x7f)
        };
        std::atomic<ssize_t> written { -1 };
        std::jthread delayedWriter([&] {
            std::this_thread::sleep_for(std::chrono::milliseconds(20));
            written.store(::write(writer.fd(), encoded.data(), encoded.size()));
        });
        std::vector<std::byte> frame;
        QVERIFY(::paperbox::internal::ipc::readFrame(reader, &frame, -1, &error));
        delayedWriter.join();
        QCOMPARE(written.load(), ssize_t(encoded.size()));
        QCOMPARE(frame, std::vector<std::byte> { std::byte(0x7f) });

        QVERIFY(!::paperbox::internal::ipc::readFrame(reader, nullptr, 0, &error));
        QVERIFY(error.find("output is null") != std::string::npos);
        QCOMPARE(::paperbox::internal::ipc::tryReadFrame(reader, nullptr, &error),
                 ::paperbox::internal::ipc::ReadStatus::Error);
        QVERIFY(error.find("output is null") != std::string::npos);
    }

    void partialFrameFailurePoisonsTheChannel()
    {
        int fds[2] { -1, -1 };
        QVERIFY(::socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, fds) == 0);
        ::paperbox::internal::ipc::CtrlChannel writer(fds[0]);
        ::paperbox::internal::ipc::CtrlChannel reader(fds[1]);
        const std::array<std::byte, 2> partialHeader { std::byte(0), std::byte(0) };
        QCOMPARE(::write(writer.fd(), partialHeader.data(), partialHeader.size()), ssize_t(partialHeader.size()));

        std::vector<std::byte> frame;
        std::string error;
        QVERIFY(!::paperbox::internal::ipc::readFrame(reader, &frame, 10, &error));
        QVERIFY(error.find("timed out") != std::string::npos);
        QVERIFY(!reader.valid());
        QVERIFY(!::paperbox::internal::ipc::readFrame(reader, &frame, 0, &error));
        QVERIFY(error.find("not connected") != std::string::npos);
    }

    void nonBlockingReaderDetectsPeerCloseDuringFrame()
    {
        int fds[2] { -1, -1 };
        QVERIFY(::socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, fds) == 0);
        ::paperbox::internal::ipc::CtrlChannel writer(fds[0]);
        ::paperbox::internal::ipc::CtrlChannel reader(fds[1]);
        const std::array<std::byte, 2> partialHeader { std::byte(0), std::byte(0) };
        QCOMPARE(::write(writer.fd(), partialHeader.data(), partialHeader.size()), ssize_t(partialHeader.size()));
        writer.close();

        std::vector<std::byte> frame;
        std::string error;
        QCOMPARE(::paperbox::internal::ipc::tryReadFrame(reader, &frame, &error),
                 ::paperbox::internal::ipc::ReadStatus::Closed);
        QVERIFY(error.find("closed during a frame") != std::string::npos);
        QVERIFY(!reader.valid());
    }

    void nonBlockingReaderDrainsFrameBeforePeerClose()
    {
        int fds[2] { -1, -1 };
        QVERIFY(::socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, fds) == 0);
        ::paperbox::internal::ipc::CtrlChannel writer(fds[0]);
        ::paperbox::internal::ipc::CtrlChannel reader(fds[1]);

        const std::array<std::byte, 5> encoded {
            std::byte(0), std::byte(0), std::byte(0), std::byte(1), std::byte(0x7f)
        };
        QCOMPARE(::write(writer.fd(), encoded.data(), encoded.size()), ssize_t(encoded.size()));
        writer.close();

        std::vector<std::byte> frame;
        std::string error;
        QCOMPARE(::paperbox::internal::ipc::tryReadFrame(reader, &frame, &error),
                 ::paperbox::internal::ipc::ReadStatus::Complete);
        QCOMPARE(frame, std::vector<std::byte> { std::byte(0x7f) });
        QCOMPARE(::paperbox::internal::ipc::tryReadFrame(reader, &frame, &error),
                 ::paperbox::internal::ipc::ReadStatus::Closed);
    }

    void nonBlockingReaderDrainsBeforeTruncatedTail_data()
    {
        QTest::addColumn<int>("payloadSize");
        QTest::addColumn<int>("tailSize");
        QTest::newRow("complete-frame") << 1 << 0;
        QTest::newRow("partial-header") << 1 << 2;
        QTest::newRow("partial-payload") << 1 << 5;
        QTest::newRow("multiple-chunks") << (64 * 1024 + 1) << 5;
    }

    void nonBlockingReaderDrainsBeforeTruncatedTail()
    {
        QFETCH(int, payloadSize);
        QFETCH(int, tailSize);
        int fds[2] { -1, -1 };
        QVERIFY(::socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, fds) == 0);
        ::paperbox::internal::ipc::CtrlChannel writer(fds[0]);
        ::paperbox::internal::ipc::CtrlChannel reader(fds[1]);
        const std::vector<std::byte> expected(static_cast<std::size_t>(payloadSize), std::byte(0x7f));
        std::vector<std::byte> encoded { std::byte((payloadSize >> 24) & 0xff),
                                         std::byte((payloadSize >> 16) & 0xff),
                                         std::byte((payloadSize >> 8) & 0xff),
                                         std::byte(payloadSize & 0xff) };
        encoded.insert(encoded.end(), expected.begin(), expected.end());
        const std::array<std::byte, 5> tail { std::byte(0), std::byte(0), std::byte(0), std::byte(4), std::byte('x') };
        encoded.insert(encoded.end(), tail.begin(), tail.begin() + tailSize);
        QCOMPARE(::write(writer.fd(), encoded.data(), encoded.size()), ssize_t(encoded.size()));
        writer.close();

        std::vector<std::byte> frame;
        std::string error;
        QCOMPARE(::paperbox::internal::ipc::tryReadFrame(reader, &frame, &error),
                 ::paperbox::internal::ipc::ReadStatus::Complete);
        QCOMPARE(frame, expected);
        QVERIFY(reader.valid());
        QCOMPARE(::paperbox::internal::ipc::tryReadFrame(reader, &frame, &error),
                 ::paperbox::internal::ipc::ReadStatus::Closed);
        QVERIFY(frame.empty());
        QVERIFY(!reader.valid());
        QVERIFY(error.find("closed during a frame") != std::string::npos);
    }

    void payloadTimeoutUsesTheWholeFrameDeadline()
    {
        int fds[2] { -1, -1 };
        QVERIFY(::socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, fds) == 0);
        ::paperbox::internal::ipc::CtrlChannel writer(fds[0]);
        ::paperbox::internal::ipc::CtrlChannel reader(fds[1]);
        const std::array<std::byte, 5> partialFrame {
            std::byte(0), std::byte(0), std::byte(0), std::byte(4), std::byte('x')
        };
        QCOMPARE(::write(writer.fd(), partialFrame.data(), partialFrame.size()), ssize_t(partialFrame.size()));

        std::vector<std::byte> frame;
        std::string error;
        QVERIFY(!::paperbox::internal::ipc::readFrame(reader, &frame, 10, &error));
        QVERIFY(error.find("timed out") != std::string::npos);
        QVERIFY(!reader.valid());
    }

    void nonBlockingFrameReaderReportsStreamState()
    {
        int fds[2] { -1, -1 };
        QVERIFY(::socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, fds) == 0);
        ::paperbox::internal::ipc::CtrlChannel writer(fds[0]);
        ::paperbox::internal::ipc::CtrlChannel reader(fds[1]);
        std::vector<std::byte> frame;

        // No bytes yet.
        QCOMPARE(::paperbox::internal::ipc::tryReadFrame(reader, &frame, nullptr),
                 ::paperbox::internal::ipc::ReadStatus::NoData);

        // A header announcing a payload that has not yet arrived must not have
        // its bytes consumed, so the stream stays synchronised.
        constexpr std::size_t PayloadSize = 16;
        const std::array<std::byte, 4> header {
            std::byte((PayloadSize >> 24) & 0xff),
            std::byte((PayloadSize >> 16) & 0xff),
            std::byte((PayloadSize >> 8) & 0xff),
            std::byte(PayloadSize & 0xff),
        };
        QCOMPARE(::write(writer.fd(), header.data(), header.size()), ssize_t(header.size()));
        std::array<std::byte, 8> partialPayload { };
        partialPayload.fill(std::byte(0xab));
        QCOMPARE(::write(writer.fd(), partialPayload.data(), partialPayload.size()), ssize_t(partialPayload.size()));
        QCOMPARE(::paperbox::internal::ipc::tryReadFrame(reader, &frame, nullptr),
                 ::paperbox::internal::ipc::ReadStatus::Partial);
        QVERIFY(frame.empty());

        // Once the remainder arrives the full frame becomes available.
        std::array<std::byte, 8> rest { };
        rest.fill(std::byte(0xcd));
        QCOMPARE(::write(writer.fd(), rest.data(), rest.size()), ssize_t(rest.size()));
        QCOMPARE(::paperbox::internal::ipc::tryReadFrame(reader, &frame, nullptr),
                 ::paperbox::internal::ipc::ReadStatus::Complete);
        QCOMPARE(frame.size(), PayloadSize);
        QCOMPARE(frame[0], std::byte(0xab));
        QCOMPARE(frame[PayloadSize - 1], std::byte(0xcd));

        // A malformed (zero-length) header is rejected without blocking.
        const std::array<std::byte, 4> zeroHeader { };
        QCOMPARE(::write(writer.fd(), zeroHeader.data(), zeroHeader.size()), ssize_t(zeroHeader.size()));
        std::string error;
        QCOMPARE(::paperbox::internal::ipc::tryReadFrame(reader, &frame, &error),
                 ::paperbox::internal::ipc::ReadStatus::Error);
        QVERIFY(error.find("invalid length") != std::string::npos);
        // A malformed frame poisons the channel, so it cannot be reused or
        // mistaken for a later frame.
        error.clear();
        QVERIFY(!::paperbox::internal::ipc::readFrame(reader, &frame, 100, &error));

        // The malformed frame already closed the channel.
        writer.close();
        QCOMPARE(::paperbox::internal::ipc::tryReadFrame(reader, &frame, nullptr),
                 ::paperbox::internal::ipc::ReadStatus::Error);
    }

    void blockingReaderRejectsClosedTruncatedFrames_data()
    {
        QTest::addColumn<QByteArray>("bytes");
        QTest::addColumn<QByteArray>("diagnostic");
        QTest::newRow("partial-header") << QByteArray::fromHex("0000") << QByteArray("closed during a frame");
        QTest::newRow("partial-payload") << QByteArray::fromHex("0000000478") << QByteArray("closed during a frame");
    }

    void blockingReaderRejectsClosedTruncatedFrames()
    {
        QFETCH(QByteArray, bytes);
        QFETCH(QByteArray, diagnostic);
        int fds[2] { -1, -1 };
        QCOMPARE(::socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, fds), 0);
        ::paperbox::internal::ipc::CtrlChannel writer(fds[0]);
        ::paperbox::internal::ipc::CtrlChannel reader(fds[1]);
        const int ownedFd = reader.fd();
        QCOMPARE(::write(writer.fd(), bytes.constData(), static_cast<std::size_t>(bytes.size())),
                 ssize_t(bytes.size()));
        writer.close();
        std::vector<std::byte> frame { std::byte { 42 } };
        std::string error;
        QVERIFY(!::paperbox::internal::ipc::readFrame(reader, &frame, 0, &error));
        QVERIFY2(error.find(diagnostic.constData()) != std::string::npos, error.c_str());
        QVERIFY(frame.empty());
        QVERIFY(!reader.valid());
        const int descriptorFlags = ::fcntl(ownedFd, F_GETFD);
        const int descriptorError = errno;
        QCOMPARE(descriptorFlags, -1);
        QCOMPARE(descriptorError, EBADF);
        QVERIFY(!::paperbox::internal::ipc::readFrame(reader, &frame, 0, &error));
        QCOMPARE(error, std::string("control socket is not connected"));
    }

    void blockingWriterRejectsClosedPeer()
    {
        int fds[2] { -1, -1 };
        QCOMPARE(::socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, fds), 0);
        ::paperbox::internal::ipc::CtrlChannel writer(fds[0]);
        ::paperbox::internal::ipc::CtrlChannel peer(fds[1]);
        const int ownedFd = writer.fd();
        peer.close();
        std::string error;
        const std::array payload { std::byte { 42 } };
        QVERIFY(!::paperbox::internal::ipc::writeFrame(writer, payload, 0, &error));
        QVERIFY(!error.empty());
        QVERIFY(!writer.valid());
        const int descriptorFlags = ::fcntl(ownedFd, F_GETFD);
        const int descriptorError = errno;
        QCOMPARE(descriptorFlags, -1);
        QCOMPARE(descriptorError, EBADF);
    }

    void blockingReaderRejectsPartialFrameWithExpiredDeadline()
    {
        int fds[2] { -1, -1 };
        QCOMPARE(::socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, fds), 0);
        ::paperbox::internal::ipc::CtrlChannel writer(fds[0]);
        ::paperbox::internal::ipc::CtrlChannel reader(fds[1]);
        const std::array<std::byte, 2> partialHeader { std::byte { 0 }, std::byte { 0 } };
        QCOMPARE(::write(writer.fd(), partialHeader.data(), partialHeader.size()), ssize_t(partialHeader.size()));

        std::vector<std::byte> frame;
        std::string error;
        QVERIFY(!::paperbox::internal::ipc::readFrame(reader, &frame, 0, &error));
        QVERIFY(error.find("timed out") != std::string::npos);
        QVERIFY(!reader.valid());
    }

    void blockingWriterTimeoutPoisonsPartiallyWrittenPayload()
    {
        int fds[2] { -1, -1 };
        QCOMPARE(::socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, fds), 0);
        ::paperbox::internal::ipc::CtrlChannel writer(fds[0]);
        ::paperbox::internal::ipc::CtrlChannel peer(fds[1]);
        QVERIFY(peer.valid());
        const int sendBuffer = 4096;
        QCOMPARE(::setsockopt(writer.fd(), SOL_SOCKET, SO_SNDBUF, &sendBuffer, sizeof(sendBuffer)), 0);

        const std::vector<std::byte> payload(1024 * 1024, std::byte { 0x5a });
        std::string error;
        QVERIFY(!::paperbox::internal::ipc::writeFrame(writer, payload, 10, &error));
        QVERIFY(error.find("timed out") != std::string::npos);
        QVERIFY(!writer.valid());
    }

    void rejectsMalformedFdPacketsAndClosesDescriptors_data()
    {
        QTest::addColumn<int>("descriptorCount");
        QTest::addColumn<int>("payloadSize");
        QTest::newRow("missing-descriptor") << 0 << 8;
        QTest::newRow("multiple-descriptors") << 2 << 8;
        QTest::newRow("truncated-ancillary-data") << 32 << 8;
        QTest::newRow("short-transfer-id") << 1 << 4;
        QTest::newRow("oversized-payload") << 1 << 9;
    }

    void fdChannelRejectsInvalidPathsAndDisconnectedOperations()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const std::string directoryPath = QFile::encodeName(dir.path()).toStdString();
        const std::string path = QFile::encodeName(dir.filePath(QStringLiteral("fd.sock"))).toStdString();
        ::paperbox::internal::ipc::FdChannel channel;
        std::string error;

        QVERIFY(!channel.listen({ }, &error));
        QCOMPARE(error, std::string("FD socket path is too long"));
        QVERIFY(!channel.valid());
        error.clear();
        QVERIFY(!channel.listen(directoryPath + std::string(108, 'x'), &error));
        QCOMPARE(error, std::string("FD socket path is too long"));
        QVERIFY(!channel.valid());
        error.clear();
        QVERIFY(!channel.listen(
            QFile::encodeName(dir.filePath(QStringLiteral("missing/fd.sock"))).toStdString(), &error));
        QVERIFY(!error.empty());
        QVERIFY(!channel.valid());
        error.clear();

        QVERIFY(!channel.send(1, 0, &error));
        QCOMPARE(error, std::string("FD channel is not connected"));
        error.clear();
        QCOMPARE(channel.receive(1, &error, 0), -1);
        QCOMPARE(error, std::string("FD channel is not connected"));
        error.clear();
        QVERIFY(!channel.connect({ }, &error));
        QCOMPARE(error, std::string("FD socket path is too long"));
        QVERIFY(!channel.valid());
        error.clear();
        QVERIFY(!channel.connect(path + std::string(108, 'x'), &error));
        QCOMPARE(error, std::string("FD socket path is too long"));
        QVERIFY(!channel.valid());
        error.clear();
        QVERIFY(!channel.connect(
            QFile::encodeName(dir.filePath(QStringLiteral("missing.sock"))).toStdString(), &error));
        QVERIFY(!error.empty());
        QVERIFY(!channel.valid());
        error.clear();

        ::paperbox::internal::ipc::FdChannel listener;
        QVERIFY2(listener.listen(path, &error), error.c_str());
        QVERIFY(!channel.connect(path, &error, ::getpid() + 1));
        QCOMPARE(error, std::string("FD socket peer identity did not match the expected process"));
        QVERIFY(!channel.valid());
        error.clear();
        QVERIFY2(channel.connect(path, &error, ::getpid()), error.c_str());
        QVERIFY(!channel.send(1, -1, &error));
        QCOMPARE(error, std::string("FD channel is not connected"));
    }

    void rejectsMalformedFdPacketsAndClosesDescriptors()
    {
        QFETCH(int, descriptorCount);
        QFETCH(int, payloadSize);
        constexpr int MaxDescriptors = 32;
        QVERIFY(descriptorCount >= 0 && descriptorCount <= MaxDescriptors);
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const auto path = QFile::encodeName(directory.filePath(QStringLiteral("fd.sock"))).toStdString();
        ::paperbox::internal::ipc::FdChannel receiver;
        ::paperbox::internal::ipc::FdChannel sender;
        std::string error;
        QVERIFY2(receiver.listen(path, &error), error.c_str());
        QVERIFY2(sender.connect(path, &error, ::getpid()), error.c_str());
        QVERIFY2(receiver.accept(&error, ::getpid()), error.c_str());
        QVERIFY(receiver.valid());
        QVERIFY(sender.valid());
        int pipeFds[2] { -1, -1 };
        QCOMPARE(::pipe2(pipeFds, O_CLOEXEC | O_NONBLOCK), 0);
        const auto closePipe = qScopeGuard([&] {
            ::close(pipeFds[0]);
            if (pipeFds[1] >= 0)
                ::close(pipeFds[1]);
        });
        const std::uint64_t transferId = 7;
        std::array<std::byte, 9> payload { };
        QVERIFY(payloadSize >= 0 && static_cast<std::size_t>(payloadSize) <= payload.size());
        std::memcpy(payload.data(), &transferId, sizeof(transferId));
        iovec iov { payload.data(), static_cast<std::size_t>(payloadSize) };
        alignas(cmsghdr) std::array<char, CMSG_SPACE(sizeof(int) * MaxDescriptors)> control { };
        msghdr message { };
        message.msg_iov = &iov;
        message.msg_iovlen = 1;
        if (descriptorCount > 0) {
            const auto descriptorBytes = sizeof(int) * static_cast<std::size_t>(descriptorCount);
            message.msg_control = control.data();
            message.msg_controllen = CMSG_SPACE(descriptorBytes);
            auto* header = CMSG_FIRSTHDR(&message);
            QVERIFY(header);
            header->cmsg_level = SOL_SOCKET;
            header->cmsg_type = SCM_RIGHTS;
            header->cmsg_len = CMSG_LEN(descriptorBytes);
            for (int index = 0; index < descriptorCount; ++index)
                std::memcpy(
                    CMSG_DATA(header) + sizeof(int) * static_cast<std::size_t>(index), &pipeFds[1], sizeof(int));
        }
        QCOMPARE(::sendmsg(sender.fd(), &message, MSG_NOSIGNAL), ssize_t(payloadSize));
        const int writeFd = std::exchange(pipeFds[1], -1);
        QCOMPARE(::close(writeFd), 0);
        // A following valid packet must survive the rejection of its predecessor.
        QFile source(QStringLiteral("/dev/null"));
        QVERIFY(source.open(QIODevice::ReadOnly));
        QVERIFY2(sender.send(transferId, source.handle(), &error), error.c_str());
        QCOMPARE(receiver.receive(transferId, &error, 0), -1);
        QCOMPARE(error, std::string("invalid FD channel packet"));
        char byte = 0;
        // Any leaked duplicate write descriptor would produce EAGAIN, not EOF.
        QCOMPARE(::read(pipeFds[0], &byte, 1), ssize_t(0));
        const int received = receiver.receive(transferId, &error, 0);
        QVERIFY2(received >= 0, error.c_str());
        const auto closeReceived = qScopeGuard([received] { ::close(received); });
        const int receivedFlags = ::fcntl(received, F_GETFD);
        QVERIFY(receivedFlags >= 0);
        QVERIFY((receivedFlags & FD_CLOEXEC) != 0);
        QVERIFY(::fcntl(source.handle(), F_GETFD) >= 0);
    }

    void staleFdPacketsReleaseTheirDescriptors()
    {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const auto path = QFile::encodeName(directory.filePath(QStringLiteral("fd.sock"))).toStdString();
        ::paperbox::internal::ipc::FdChannel receiver;
        ::paperbox::internal::ipc::FdChannel sender;
        std::string error;
        QVERIFY2(receiver.listen(path, &error), error.c_str());
        QVERIFY2(sender.connect(path, &error, ::getpid()), error.c_str());
        QVERIFY2(receiver.accept(&error, ::getpid()), error.c_str());
        int pipeFds[2] { -1, -1 };
        QCOMPARE(::pipe2(pipeFds, O_CLOEXEC | O_NONBLOCK), 0);
        const auto closePipe = qScopeGuard([&] {
            ::close(pipeFds[0]);
            if (pipeFds[1] >= 0)
                ::close(pipeFds[1]);
        });
        QVERIFY2(sender.send(1, pipeFds[1], &error), error.c_str());
        const int writeFd = std::exchange(pipeFds[1], -1);
        QCOMPARE(::close(writeFd), 0);
        QFile source(QStringLiteral("/dev/null"));
        QVERIFY(source.open(QIODevice::ReadOnly));
        QVERIFY2(sender.send(2, source.handle(), &error), error.c_str());
        const int received = receiver.receive(2, &error, 5000);
        QVERIFY2(received >= 0, error.c_str());
        const auto closeReceived = qScopeGuard([received] { ::close(received); });
        char byte = 0;
        QCOMPARE(::read(pipeFds[0], &byte, 1), ssize_t(0));
        const int receivedFlags = ::fcntl(received, F_GETFD);
        QVERIFY(receivedFlags >= 0);
        QVERIFY((receivedFlags & FD_CLOEXEC) != 0);
        sender.close();
        QVERIFY(!sender.valid());
        receiver.close();
        QVERIFY(!receiver.valid());
        // The transferred descriptor is owned independently of its channel.
        QVERIFY(::fcntl(received, F_GETFD) >= 0);
    }

    void fdChannelTransfersDescriptorAndSkipsStaleTransfers()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString path = dir.filePath(QStringLiteral("fd.sock"));
        ::paperbox::internal::ipc::FdChannel listener;
        std::string error;
        QVERIFY2(listener.listen(QFile::encodeName(path).toStdString(), &error), error.c_str());

        std::atomic_bool accepted { false };
        std::string acceptError;
        std::jthread acceptThread([&] { accepted = listener.accept(&acceptError); });
        ::paperbox::internal::ipc::FdChannel peer;
        QVERIFY(peer.connect(QFile::encodeName(path).toStdString(), &error));
        acceptThread.join();
        QVERIFY2(accepted, acceptError.c_str());

        // A control request without its descriptor must not indefinitely block
        // the owning worker event loop.
        QCOMPARE(listener.receive(999, &error, 20), -1);
        QVERIFY(QString::fromStdString(error).contains(QStringLiteral("timed out")));

        const QString filePath = dir.filePath(QStringLiteral("payload"));
        QFile file(filePath);
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write("payload");
        file.close();
        const int sourceFd = ::open(QFile::encodeName(filePath).constData(), O_RDONLY | O_CLOEXEC);
        QVERIFY(sourceFd >= 0);

        std::string sendError;
        std::jthread delayedTransfer([&] {
            std::this_thread::sleep_for(std::chrono::milliseconds(20));
            if (!peer.send(43, sourceFd, &sendError))
                peer.close();
        });
        const int delayed = listener.receive(43, &error, -1);
        delayedTransfer.join();
        QVERIFY2(delayed >= 0, sendError.c_str());
        ::close(delayed);

        QVERIFY(peer.send(42, sourceFd, &error));
        // A well-formed packet with a stale transfer id is an orphan from an
        // abandoned submission: it is discarded and the scan continues until
        // the expected id or the deadline. The expected id is never queued, so
        // the receive times out after discarding the stale packet.
        const int orphaned = listener.receive(41, &error, 100);
        QCOMPARE(orphaned, -1);
        QVERIFY(QString::fromStdString(error).contains(QStringLiteral("timed out")));
        // A freshly queued transfer of the same id is received normally.
        QVERIFY(peer.send(42, sourceFd, &error));
        const int rescued = listener.receive(42, &error);
        QVERIFY(rescued >= 0);
        ::close(rescued);

        // A stale head does not block a matching transfer queued behind it.
        QVERIFY(peer.send(44, sourceFd, &error));
        QVERIFY(peer.send(45, sourceFd, &error));
        const int rescuedFromBehind = listener.receive(45, &error);
        QVERIFY(rescuedFromBehind >= 0);
        ::close(rescuedFromBehind);
        // The skipped transfer 44 was discarded, not left queued.
        QCOMPARE(listener.receive(44, &error, 50), -1);
        QVERIFY(QString::fromStdString(error).contains(QStringLiteral("timed out")));

        QVERIFY(peer.send(42, sourceFd, &error));
        // SCM_RIGHTS keeps its own reference once sendmsg succeeds. Closing the
        // sender descriptor before receive must not invalidate the transfer.
        ::close(sourceFd);
        const int valid = listener.receive(42, &error);
        QVERIFY(valid >= 0);

        // A mapping also remains valid after its received descriptor closes,
        // matching the render frame lifecycle used by QImage.
        constexpr std::size_t payloadSize = 7;
        void* mapping = ::mmap(nullptr, payloadSize, PROT_READ, MAP_PRIVATE, valid, 0);
        QVERIFY(mapping != MAP_FAILED);
        ::close(valid);
        QCOMPARE(static_cast<const char*>(mapping)[0], 'p');
        QCOMPARE(::munmap(mapping, payloadSize), 0);
    }

    void fdReceiveHonorsDeadlineWithQueuedPackets_data()
    {
        QTest::addColumn<int>("timeoutMs");
        QTest::addColumn<bool>("queueStale");
        QTest::addColumn<bool>("expectSuccess");
        QTest::newRow("zero-matching") << 0 << false << true;
        QTest::newRow("zero-stale") << 0 << true << false;
        QTest::newRow("finite-stale") << 1000 << true << true;
        QTest::newRow("infinite-stale") << -1 << true << true;
    }

    void fdReceiveHonorsDeadlineWithQueuedPackets()
    {
        QFETCH(int, timeoutMs);
        QFETCH(bool, queueStale);
        QFETCH(bool, expectSuccess);
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const auto path = QFile::encodeName(dir.filePath(QStringLiteral("fd.sock"))).toStdString();
        ::paperbox::internal::ipc::FdChannel receiver;
        ::paperbox::internal::ipc::FdChannel sender;
        std::string error;
        QVERIFY2(receiver.listen(path, &error), error.c_str());
        QVERIFY2(sender.connect(path, &error, ::getpid()), error.c_str());
        QVERIFY2(receiver.accept(&error, ::getpid()), error.c_str());
        QFile source(QStringLiteral("/dev/null"));
        QVERIFY(source.open(QIODevice::ReadOnly));
        if (queueStale)
            QVERIFY2(sender.send(1, source.handle(), &error), error.c_str());
        QVERIFY2(sender.send(2, source.handle(), &error), error.c_str());

        const int received = receiver.receive(2, &error, timeoutMs);
        const bool success = received >= 0;
        if (success)
            ::close(received);
        QCOMPARE(success, expectSuccess);
        if (!expectSuccess) {
            QVERIFY(error.find("timed out") != std::string::npos);
            // Expiration must leave the next packet and its descriptor queued.
            const int pending = receiver.receive(2, &error, 0);
            QVERIFY2(pending >= 0, error.c_str());
            ::close(pending);
        }
    }

    void formFieldRoundTripSerialization()
    {
        ::paperbox::model::FormField field;
        field.handle = "g1-f2-o42";
        field.page = 2;
        field.pdfObjectNumber = 42;
        field.fieldObjectNumber = 10;
        field.type = ::paperbox::model::FormFieldType::ComboBox;
        field.partialName = "Country";
        field.uiName = "Select Country";
        field.fullyQualifiedName = "User.Profile.Country";
        field.groupName = "User.Profile";
        field.rectangle = { 0.1, 0.2, 0.6, 0.4 };
        field.readOnly = false;
        field.visible = true;
        field.printable = true;
        field.text = "Canada";
        field.formatHint = "yyyy/mm/dd";
        field.maximumLength = 100;
        field.multiline = false;
        field.password = false;
        field.checked = false;
        field.onState = "Yes";
        field.radiosInUnison = true;
        field.choices = { "United States", "Canada", "Mexico" };
        field.exportValues = { "US", "CA", "MX" };
        field.currentChoices = { 1 };
        field.editableCombo = true;
        field.multiSelect = false;

        QVERIFY(::paperbox::model::isValidFormField(field));

        ::paperbox::model::PageInfo pageInfo;
        pageInfo.number = 2;
        pageInfo.formFields.push_back(field);

        std::string error;
        const ::paperbox::internal::protocol::ResponseMessage responseMsg {
            101, ::paperbox::internal::protocol::OpenResponse { { pageInfo }, 0, { } }, std::nullopt
        };
        const auto encoded = ::paperbox::internal::ipc::zpp_codec::encode(responseMsg, &error);
        QVERIFY(encoded.has_value());

        ::paperbox::internal::protocol::ResponseMessage decoded;
        QVERIFY(::paperbox::internal::ipc::zpp_codec::decode(*encoded, &decoded, &error));
        const auto* openRes = std::get_if<::paperbox::internal::protocol::OpenResponse>(&decoded.payload);
        QVERIFY(openRes != nullptr);
        QCOMPARE(openRes->pages.size(), std::size_t(1));
        QCOMPARE(openRes->pages[0].formFields.size(), std::size_t(1));

        const auto& decField = openRes->pages[0].formFields[0];
        QCOMPARE(decField.handle, field.handle);
        QCOMPARE(decField.page, field.page);
        QCOMPARE(decField.pdfObjectNumber, field.pdfObjectNumber);
        QCOMPARE(decField.fieldObjectNumber, field.fieldObjectNumber);
        QCOMPARE(decField.type, field.type);
        QCOMPARE(decField.partialName, field.partialName);
        QCOMPARE(decField.uiName, field.uiName);
        QCOMPARE(decField.fullyQualifiedName, field.fullyQualifiedName);
        QCOMPARE(decField.groupName, field.groupName);
        QCOMPARE(decField.rectangle.left, field.rectangle.left);
        QCOMPARE(decField.rectangle.right, field.rectangle.right);
        QCOMPARE(decField.readOnly, field.readOnly);
        QCOMPARE(decField.visible, field.visible);
        QCOMPARE(decField.printable, field.printable);
        QCOMPARE(decField.text, field.text);
        QCOMPARE(decField.formatHint, field.formatHint);
        QCOMPARE(decField.maximumLength, field.maximumLength);
        QCOMPARE(decField.radiosInUnison, field.radiosInUnison);
        QCOMPARE(decField.choices, field.choices);
        QCOMPARE(decField.exportValues, field.exportValues);
        QCOMPARE(decField.currentChoices, field.currentChoices);
        QCOMPARE(decField.editableCombo, field.editableCombo);
        QCOMPARE(decField.multiSelect, field.multiSelect);
    }

    void validatesFormRequestHandles_data()
    {
        QTest::addColumn<QByteArray>("handle");
        QTest::addColumn<QString>("failure");
        QTest::newRow("valid") << QByteArray("widget-1") << QString();
        QTest::newRow("maximum-length") << QByteArray(
            static_cast<qsizetype>(::paperbox::limit::MaxFormFieldHandleBytes), 'h')
                                        << QString();
        QTest::newRow("empty") << QByteArray() << QStringLiteral("length");
        QTest::newRow("oversized") << QByteArray(static_cast<qsizetype>(::paperbox::limit::MaxFormFieldHandleBytes + 1),
                                                 'h')
                                   << QStringLiteral("length");
        QTest::newRow("invalid-utf8") << QByteArray::fromHex("c328") << QStringLiteral("encoding");
        QTest::newRow("embedded-nul") << QByteArray("a\0b", 3) << QStringLiteral("encoding");
    }

    void validatesFormRequestHandles()
    {
        QFETCH(QByteArray, handle);
        QFETCH(QString, failure);
        const std::string value(handle.constData(), static_cast<std::size_t>(handle.size()));
        const auto check = [&](const auto& request, auto validate, const QString& operation) {
            std::string_view reason = "unchanged";
            const bool accepted = failure.isEmpty();
            QCOMPARE(validate(request, &reason), accepted);
            const QString expected = accepted ? QStringLiteral("unchanged")
                                              : QStringLiteral("invalid form %1 handle %2").arg(operation, failure);
            QCOMPARE(QString::fromUtf8(reason.data(), static_cast<qsizetype>(reason.size())), expected);
            QCOMPARE(validate(request, nullptr), accepted);
        };
        check(::paperbox::model::FormUpdateRequest { value, ::paperbox::model::FormTextValue { "text" } },
              ::paperbox::model::isValidFormUpdateRequest,
              QStringLiteral("update"));
        check(::paperbox::model::FormResetRequest { value },
              ::paperbox::model::isValidFormResetRequest,
              QStringLiteral("reset"));
        check(::paperbox::model::FormButtonClickRequest { value },
              ::paperbox::model::isValidFormButtonClickRequest,
              QStringLiteral("button"));
    }

    void formFieldValidationRejectsMalformedInput()
    {
        // Malformed UTF-8 in the field name
        {
            ::paperbox::model::FormField field;
            field.handle = "g1-f0-o1";
            field.page = 0;
            field.rectangle = { 0.0, 0.0, 1.0, 1.0 };
            field.partialName = std::string("\xFF\xFE", 2); // Invalid UTF-8

            std::string_view reason;
            QVERIFY(!::paperbox::model::isValidFormField(field, &reason));
            QVERIFY(reason.find("UTF-8") != std::string_view::npos);
        }

        // Embedded NUL in the field text
        {
            ::paperbox::model::FormField field;
            field.handle = "g1-f0-o1";
            field.page = 0;
            field.rectangle = { 0.0, 0.0, 1.0, 1.0 };
            field.text = std::string("test\0injection", 14);

            std::string_view reason;
            QVERIFY(!::paperbox::model::isValidFormField(field, &reason));
            QVERIFY(reason.find("NUL") != std::string_view::npos);
        }

        // Inverted, non-finite, and out-of-range rectangles
        {
            ::paperbox::model::FormField field;
            field.handle = "g1-f0-o1";
            field.page = 0;
            field.rectangle = { 0.8, 0.1, 0.2, 0.9 }; // Inverted (left > right)
            QVERIFY(!::paperbox::model::isValidFormField(field));

            field.rectangle = { 0.0, 0.0, std::numeric_limits<double>::quiet_NaN(), 1.0 };
            QVERIFY(!::paperbox::model::isValidFormField(field));

            field.rectangle = { -0.1, 0.0, 1.0, 1.0 }; // Out of normalized range
            QVERIFY(!::paperbox::model::isValidFormField(field));
        }

        // Choice indices: out of bounds, multi without flag, multi with flag
        {
            ::paperbox::model::FormField field;
            field.handle = "g1-f0-o1";
            field.page = 0;
            field.type = ::paperbox::model::FormFieldType::ListBox;
            field.rectangle = { 0.0, 0.0, 1.0, 1.0 };
            field.choices = { "OptionA", "OptionB" };
            field.currentChoices = { 2 }; // Out of bounds

            QVERIFY(!::paperbox::model::isValidFormField(field));

            // Multiple choices on non-multiSelect
            field.currentChoices = { 0, 1 };
            field.multiSelect = false;
            QVERIFY(!::paperbox::model::isValidFormField(field));

            // Allowed on multiSelect
            field.multiSelect = true;
            QVERIFY(::paperbox::model::isValidFormField(field));
        }
    }

    void formFieldLabelLimits_data()
    {
        QTest::addColumn<int>("bytes");
        QTest::addColumn<bool>("accepted");
        const int limit = static_cast<int>(::paperbox::limit::MaxFormFieldStringBytes);
        QTest::newRow("above-name-limit") << static_cast<int>(::paperbox::limit::MaxFormNameBytes + 1) << true;
        QTest::newRow("at-label-limit") << limit << true;
        QTest::newRow("above-label-limit") << limit + 1 << false;
    }

    void formFieldLabelLimits()
    {
        QFETCH(int, bytes);
        QFETCH(bool, accepted);
        ::paperbox::model::FormField field;
        field.handle = "g1-f0-o1";
        field.page = 0;
        field.rectangle = { 0.0, 0.0, 1.0, 1.0 };
        field.uiName.assign(static_cast<std::size_t>(bytes), 'X');
        QCOMPARE(::paperbox::model::isValidFormField(field), accepted);
    }

    void formFieldFormatHintLimits_data()
    {
        QTest::addColumn<QByteArray>("format");
        QTest::addColumn<bool>("accepted");
        const int limit = static_cast<int>(::paperbox::limit::MaxFormFormatHintBytes);
        QTest::newRow("empty") << QByteArray() << true;
        QTest::newRow("date") << QByteArray("yyyy/mm/dd") << true;
        QTest::newRow("at-limit") << QByteArray(limit, 'd') << true;
        QTest::newRow("above-limit") << QByteArray(limit + 1, 'd') << false;
        QTest::newRow("embedded-nul") << QByteArray("yy\0mm", 5) << false;
        QTest::newRow("invalid-utf8") << QByteArray("\xff") << false;
    }

    void formFieldFormatHintLimits()
    {
        QFETCH(QByteArray, format);
        QFETCH(bool, accepted);
        ::paperbox::model::FormField field;
        field.handle = "g1-f0-o1";
        field.page = 0;
        field.rectangle = { 0.0, 0.0, 1.0, 1.0 };
        field.formatHint = format.toStdString();
        QCOMPARE(::paperbox::model::isValidFormField(field), accepted);
    }

    void formChoiceSelectionAndCustomTextRoundTrip()
    {
        std::string error;
        const ::paperbox::internal::protocol::RequestMessage selectReq {
            10, ::paperbox::model::FormUpdateRequest { "h1", ::paperbox::model::FormChoiceSelection { { 0, 2 } } }
        };
        const auto encodedSelect = ::paperbox::internal::ipc::zpp_codec::encode(selectReq, &error);
        QVERIFY(encodedSelect.has_value());

        ::paperbox::internal::protocol::RequestMessage decodedSelect;
        QVERIFY(::paperbox::internal::ipc::zpp_codec::decode(*encodedSelect, &decodedSelect, &error));
        const auto* updateReq1 = std::get_if<::paperbox::model::FormUpdateRequest>(&decodedSelect.payload);
        QVERIFY(updateReq1 != nullptr);
        const auto* selVal = std::get_if<::paperbox::model::FormChoiceSelection>(&updateReq1->value);
        QVERIFY(selVal != nullptr);
        QCOMPARE(selVal->selectedIndices, std::vector<int>({ 0, 2 }));

        const ::paperbox::internal::protocol::RequestMessage customReq {
            11,
            ::paperbox::model::FormUpdateRequest { "h2", ::paperbox::model::FormChoiceCustomText { "CustomString" } }
        };
        const auto encodedCustom = ::paperbox::internal::ipc::zpp_codec::encode(customReq, &error);
        QVERIFY(encodedCustom.has_value());

        ::paperbox::internal::protocol::RequestMessage decodedCustom;
        QVERIFY(::paperbox::internal::ipc::zpp_codec::decode(*encodedCustom, &decodedCustom, &error));
        const auto* updateReq2 = std::get_if<::paperbox::model::FormUpdateRequest>(&decodedCustom.payload);
        QVERIFY(updateReq2 != nullptr);
        const auto* custVal = std::get_if<::paperbox::model::FormChoiceCustomText>(&updateReq2->value);
        QVERIFY(custVal != nullptr);
        QCOMPARE(custVal->text, std::string("CustomString"));
    }

    void formButtonClickRoundTrip()
    {
        std::string error;
        const ::paperbox::internal::protocol::RequestMessage request {
            12, ::paperbox::model::FormButtonClickRequest { "button-42" }
        };
        const auto encoded = ::paperbox::internal::ipc::zpp_codec::encode(request, &error);
        QVERIFY2(encoded.has_value(), error.c_str());

        ::paperbox::internal::protocol::RequestMessage decoded;
        QVERIFY2(::paperbox::internal::ipc::zpp_codec::decode(*encoded, &decoded, &error), error.c_str());
        const auto* click = std::get_if<::paperbox::model::FormButtonClickRequest>(&decoded.payload);
        QVERIFY(click != nullptr);
        QCOMPARE(click->handle, std::string("button-42"));
    }

#ifdef PAPERBOX_DEBUG_ENABLED
    void signingPayloadDoesNotExposeSecrets()
    {
        const ::paperbox::internal::protocol::SignInput payload { 1, "nonce", { "cert", { 1, 2, 3 } } };
        const QString formatted = QString::fromStdString(::paperbox::internal::ipc::debug::notification({ payload }));
        QVERIFY(formatted.contains(QStringLiteral("cert")));
        QVERIFY(!formatted.contains(QStringLiteral("0x010203")));
    }

    void formPayloadDoesNotExposeSensitiveData()
    {
        ::paperbox::model::FormField field;
        field.handle = "h-secret";
        field.fullyQualifiedName = "User.Password";
        field.rectangle = { 0.1, 0.1, 0.9, 0.9 };
        field.text = "UltraSecretPassword999";

        ::paperbox::model::PageInfo pageInfo;
        pageInfo.number = 0;
        pageInfo.formFields.push_back(field);

        std::ostringstream pageOut;
        ::paperbox::internal::ipc::debug::detail::page(pageOut, pageInfo);
        const QString pageFormatted = QString::fromStdString(pageOut.str());
        QVERIFY(!pageFormatted.contains(QStringLiteral("UltraSecretPassword999")));
        QVERIFY(pageFormatted.contains(QStringLiteral("[redacted]")));

        const ::paperbox::internal::protocol::RequestMessage updateReq {
            5,
            ::paperbox::model::FormUpdateRequest { "h-secret",
                                                   ::paperbox::model::FormTextValue { "CreditCardNumber1234" } }
        };
        const QString updateFormatted = QString::fromStdString(::paperbox::internal::ipc::debug::request(updateReq));
        QVERIFY(!updateFormatted.contains(QStringLiteral("CreditCardNumber1234")));
        QVERIFY(updateFormatted.contains(QStringLiteral("[redacted]")));
    }
#endif
};

QTEST_GUILESS_MAIN(TestTransport)

#include "transport.moc"
