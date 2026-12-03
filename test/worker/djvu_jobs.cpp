// SPDX-FileCopyrightText: 2026 l4rzy <me@23ro.org>
// SPDX-License-Identifier: GPL-3.0-or-later

#include "engine/djvu/document.hpp"
#include <mupdf/fitz.h>

#include <QCoreApplication>
#include <QProcess>
#include <QTest>
#include <array>
#include <cstdlib>
#include <fcntl.h>
#include <string_view>

namespace {

bool stall = false;
fz_cookie* cancel = nullptr;
int statusCalls = 0;

} // namespace

extern "C" ddjvu_status_t __real_ddjvu_job_status(ddjvu_job_t* job);

extern "C" ddjvu_status_t __wrap_ddjvu_job_status(ddjvu_job_t* job)
{
    if (stall)
        return DDJVU_JOB_STARTED;
    if (cancel) {
        cancel->abort = 1;
        if (++statusCalls < 3)
            return DDJVU_JOB_STARTED;
    }
    return __real_ddjvu_job_status(job);
}

class TestDjvuJobs : public QObject {
    Q_OBJECT
  private slots:

    void cancellationDrainsDecoder()
    {
        paperbox::worker::engine::DjvuDocument document;
        QVERIFY(document.openFd(::open(TEST_DJVU_DIR "/single.djvu", O_RDONLY | O_CLOEXEC), {}));
        alignas(std::uint32_t) std::array<unsigned char, 64> pixels;
        fz_cookie cookie{};
        cancel = &cookie;
        statusCalls = 0;
        const bool rendered = document.renderToBuffer({0, 4, 4, std::nullopt, &cookie}, pixels.data(), 16);
        cancel = nullptr;
        QVERIFY(!rendered);
        QVERIFY(statusCalls >= 3);
        QVERIFY(document.renderToBuffer({0, 4, 4, std::nullopt, nullptr}, pixels.data(), 16));
    }

    void timeoutTerminatesWorker()
    {
        QProcess child;
        child.start(QCoreApplication::applicationFilePath(), {"--timeout-probe"});
        QVERIFY(child.waitForStarted());
        QVERIFY(child.waitForFinished(15000));
        QCOMPARE(child.exitStatus(), QProcess::NormalExit);
        QCOMPARE(child.exitCode(), EXIT_FAILURE);
    }
};

int main(int argc, char** argv)
{
    if (argc == 2 && std::string_view(argv[1]) == "--timeout-probe") {
        stall = true;
        paperbox::worker::engine::DjvuDocument document;
        (void)document.openFd(::open(TEST_DJVU_DIR "/single.djvu", O_RDONLY | O_CLOEXEC), {});
        return 42; // A stalled decoder must terminate the process, never return.
    }
    QCoreApplication app(argc, argv);
    TestDjvuJobs test;
    return QTest::qExec(&test, argc, argv);
}

#include "djvu_jobs.moc"
