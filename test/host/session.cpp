// SPDX-FileCopyrightText: 2026 l4rzy <me@23ro.org>
// SPDX-License-Identifier: GPL-3.0-or-later
#include "host/transport/worker_connection.hpp"
#include "internal/protocol/types.hpp"
#include <cstdio>
#include <cstdlib>
#include <limits>

#define CHECK(condition)                                                                                               \
    do {                                                                                                               \
        if (!(condition)) {                                                                                            \
            std::fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #condition);                                       \
            return false;                                                                                              \
        }                                                                                                              \
    } while (false)

namespace paperbox::host {

struct TransportTests {
    static bool pageLinksMoveIntoOwnedEvents()
    {
        std::vector<Event> events;
        WorkerSession session([&](Event event) { events.push_back(std::move(event)); });
        session.m_linkGeneration = 1;
        const ::paperbox::model::Link* originalLinks = nullptr;
        {
            ::paperbox::model::Link link;
            link.right = link.bottom = 1;
            link.target.uri = std::string(256, 'a');
            ::paperbox::internal::protocol::NotificationMessage notification {
                ::paperbox::internal::protocol::PageLinksNotification {
                    1, { ::paperbox::model::PageLinks { 0, { link } } }, false, { } }
            };
            originalLinks = std::get<::paperbox::internal::protocol::PageLinksNotification>(notification.payload)
                                .pages.front()
                                .links.data();
            CHECK(session.handleNotification(std::move(notification)));
        }
        CHECK(events.size() == 1);
        const auto& links = std::get<signal::PageLinksReadyEvent>(events.front()).pages.front().links;
        CHECK(links.data() == originalLinks && links.front().target.uri == std::string(256, 'a'));
        return true;
    }

    static bool stoppedConnectionsWakeOnCommands()
    {
        WorkerSession session;
        CHECK(session.pollTimeout() == -1);
        session.m_exportDeadline = std::chrono::steady_clock::now() + std::chrono::seconds(1);
        CHECK(session.pollTimeout() == 50);
        session.m_exportDeadline = std::chrono::steady_clock::now() - std::chrono::seconds(1);
        CHECK(session.pollTimeout() == 0);
        WorkerConnection connection;
        connection.commitSessionReady();
        CHECK(connection.state() == State::Ready);
        connection.stop();
        CHECK(connection.state() == State::Stopped);
        return true;
    }

    static bool validatesPageLinkNotifications()
    {
        enum class Fault { None, Nan, Inverted, UriNul, NegativePage };
        for (const auto fault : { Fault::None, Fault::Nan, Fault::Inverted, Fault::UriNul, Fault::NegativePage }) {
            ::paperbox::model::Link link;
            link.left = link.top = 0;
            link.right = link.bottom = 1;
            if (fault == Fault::Nan)
                link.left = std::numeric_limits<double>::quiet_NaN();
            if (fault == Fault::Inverted)
                link.right = -1;
            if (fault == Fault::UriNul)
                link.target.uri = std::string(1, '\0');
            std::vector<Event> events;
            WorkerSession session([&](Event event) { events.push_back(std::move(event)); });
            session.m_linkGeneration = 1;
            const ::paperbox::internal::protocol::NotificationMessage notification {
                ::paperbox::internal::protocol::PageLinksNotification {
                    1,
                    { ::paperbox::model::PageLinks { fault == Fault::NegativePage ? -1 : 0, { link } } },
                    false,
                    { } }
            };
            std::string error;
            CHECK(session.handleNotification(notification, &error) == (fault == Fault::None));
            CHECK(events.size() == (fault == Fault::None ? 1u : 0u));
            CHECK(error.empty() == (fault == Fault::None));
        }
        return true;
    }

    static bool invalidRendersDoNotTransferDescriptors()
    {
        struct Case {
            int page, width, height;
            std::optional<::paperbox::model::RenderTile> tile;
            bool includeLinks;
        };

        for (const auto& row : { Case { -1, 16, 16, { }, false },
                                 Case { 0, 0, 16, { }, false },
                                 Case { 0, 16, -1, { }, false },
                                 Case { 0, 16, 16, ::paperbox::model::RenderTile { 17, 0, 1, 1 }, false },
                                 Case { 0, 16, 16, { }, true } }) {
            WorkerSession session;
            CHECK(!session.renderPage({ row.page, row.width, row.height, row.tile, row.includeLinks }, 0));
            CHECK(session.m_nextTransfer == 1 && session.m_nextId == 1);
        }
        return true;
    }

    static bool closingDiscardsExportAndStaleCompletion()
    {
        char pattern[] = "/tmp/paperbox-session-XXXXXX";
        CHECK(::mkdtemp(pattern));

        struct Cleanup {
            std::filesystem::path path;

            ~Cleanup()
            {
                std::error_code error;
                std::filesystem::remove_all(path, error);
            }
        } cleanup { pattern };

        std::vector<Event> events;
        WorkerSession session([&](Event event) { events.push_back(std::move(event)); });
        const auto target = cleanup.path / "export.pdf";
        auto file = OutputFile::create(target);
        CHECK(file);
        const auto staged = file->stagedPath();
        session.m_export = WorkerSession::PendingExport { std::move(*file), target, 42 };
        session.m_exportDeadline = std::chrono::steady_clock::now() + std::chrono::seconds(30);
        CHECK(!session.close()); // disconnected close still clears local state
        CHECK(!session.m_export && !session.m_exportDeadline);
        CHECK(!std::filesystem::exists(staged) && !std::filesystem::exists(target));
        CHECK(session.handleNotification(::paperbox::internal::protocol::NotificationMessage {
            ::paperbox::signal::ExportProgressEvent { 42, 0, 0, ::paperbox::model::ExportPhase::Succeeded, { } } }));
        CHECK(events.empty() && !std::filesystem::exists(target));
        return true;
    }
};

} // namespace paperbox::host

int main()
{
    return ::paperbox::host::TransportTests::invalidRendersDoNotTransferDescriptors()
            && ::paperbox::host::TransportTests::closingDiscardsExportAndStaleCompletion()
            && ::paperbox::host::TransportTests::validatesPageLinkNotifications()
            && ::paperbox::host::TransportTests::pageLinksMoveIntoOwnedEvents()
            && ::paperbox::host::TransportTests::stoppedConnectionsWakeOnCommands()
        ? 0
        : 1;
}
