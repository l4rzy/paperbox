// SPDX-License-Identifier: GPL-3.0-or-later
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

namespace {

int unavailable(const char* operation, int error)
{
    std::fprintf(stderr, "IPC preflight %s: %s\n", operation, std::strerror(error));
    return error == EPERM || error == EACCES ? 77 : 1;
}

} // namespace

int main(int argc, char** argv)
{
    if (argc < 2)
        return 1;
    for (int type : { SOCK_STREAM, SOCK_SEQPACKET }) {
        int pair[2];
        if (::socketpair(AF_UNIX, type | SOCK_CLOEXEC, 0, pair) != 0)
            return unavailable("socketpair", errno);
        const auto sent = ::send(pair[0], "x", 1, MSG_NOSIGNAL);
        const auto error = errno;
        ::close(pair[0]);
        ::close(pair[1]);
        if (sent != 1)
            return unavailable("send", sent < 0 ? error : EIO);
    }
    char pattern[] = "/tmp/paperbox-ipc-probe-XXXXXX";
    if (!::mkdtemp(pattern))
        return unavailable("mkdtemp", errno);
    const std::string path = std::string(pattern) + "/socket";
    const int fd = ::socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    int result = 0;
    if (fd < 0)
        result = unavailable("socket", errno);
    else {
        sockaddr_un address { };
        address.sun_family = AF_UNIX;
        std::memcpy(address.sun_path, path.c_str(), path.size() + 1);
        if (::bind(fd, reinterpret_cast<const sockaddr*>(&address), sizeof(address)) != 0)
            result = unavailable("bind", errno);
        ::close(fd);
    }
    ::unlink(path.c_str());
    ::rmdir(pattern);
    if (result)
        return result;
    ::execv(argv[1], argv + 1);
    std::perror("exec test");
    return 1;
}
