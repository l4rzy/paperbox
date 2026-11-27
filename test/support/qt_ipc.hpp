#pragma once
#include <QTest>
#include <cerrno>
#include <sys/socket.h>
#include <unistd.h>

inline int ipcProbeError()
{
    int sockets[2];
    if (::socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, sockets) != 0)
        return errno;
    const auto sent = ::send(sockets[0], "x", 1, MSG_NOSIGNAL);
    const int error = sent == 1 ? 0 : sent < 0 ? errno : EIO;
    ::close(sockets[0]);
    ::close(sockets[1]);
    return error;
}

#define REQUIRE_IPC()                                                                                                  \
    do {                                                                                                               \
        const int ipcError = ipcProbeError();                                                                          \
        if (ipcError == EPERM || ipcError == EACCES)                                                                   \
            QSKIP("Execution sandbox denies Unix socket operations");                                                  \
        QCOMPARE(ipcError, 0);                                                                                         \
    } while (false)
