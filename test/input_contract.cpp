// SPDX-License-Identifier: GPL-3.0-or-later
#include "host/io/input_file.hpp"
#include <array>
#include <cstdlib>
#include <fcntl.h>
#include <unistd.h>

int main()
{
    char path[] = "/tmp/paperbox-input-XXXXXX";
    paperbox::FileDescriptor fd(::mkstemp(path));
    if (!fd)
        return EXIT_FAILURE;
    ::unlink(path);
    if (::write(fd.get(), "abc", 3) != 3 || ::lseek(fd.get(), 2, SEEK_SET) != 2)
        return EXIT_FAILURE;
    const auto flags = ::fcntl(fd.get(), F_GETFL);
    {
        auto input = ::paperbox::InputFile::borrow(fd.get());
        if (!input || !(::fcntl(input->descriptor(), F_GETFD) & FD_CLOEXEC))
            return EXIT_FAILURE;
        char value = 0;
        if (::read(input->descriptor(), &value, 1) != 1 || value != 'a')
            return EXIT_FAILURE;
        if (::lseek(fd.get(), 0, SEEK_CUR) != 2 || ::fcntl(fd.get(), F_GETFL) != flags)
            return EXIT_FAILURE;
    }
    if (::fcntl(fd.get(), F_GETFD) < 0)
        return EXIT_FAILURE;
    paperbox::FileDescriptor directory(::open("/tmp", O_RDONLY | O_DIRECTORY | O_CLOEXEC));
    const std::array<int, 2> invalid { -1, directory.get() };
    for (int value : invalid)
        if (::paperbox::InputFile::borrow(value))
            return EXIT_FAILURE;
    int pipes[2];
    if (::pipe2(pipes, O_CLOEXEC) != 0)
        return EXIT_FAILURE;
    paperbox::FileDescriptor reader(pipes[0]), writer(pipes[1]);
    if (::paperbox::InputFile::borrow(reader.get()))
        return EXIT_FAILURE;
    return EXIT_SUCCESS;
}
