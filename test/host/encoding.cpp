// SPDX-FileCopyrightText: 2026 l4rzy <me@23ro.org>
// SPDX-License-Identifier: GPL-3.0-or-later
#include "host/caching/encoding.hpp"
#include <algorithm>
#include <array>
#include <cstdio>

#define CHECK(condition)                                                                                               \
    do {                                                                                                               \
        if (!(condition)) {                                                                                            \
            std::fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #condition);                                       \
            return false;                                                                                              \
        }                                                                                                              \
    } while (false)

namespace {

using ::paperbox::host::caching::detail::Reader;
using ::paperbox::host::caching::detail::Writer;

bool preservesBigEndianEncoding()
{
    constexpr std::array<std::uint8_t, 26> expected{0x01, 0x23, 0x45, 0x67, 0x89, 0xab, 0xcd, 0xef, 0x01,
                                                    0x23, 0x45, 0x67, 0x89, 0xab, 0xff, 0xff, 0xff, 0xfe,
                                                    0x3f, 0xf0, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00};
    Writer writer(expected.size());
    writer.integer(std::uint16_t(0x0123));
    writer.integer(std::uint32_t(0x456789ab));
    writer.integer(std::uint64_t(0xcdef0123456789ab));
    writer.integer(std::int32_t(-2));
    writer.real(1.0);
    CHECK(writer.valid() && std::ranges::equal(writer.data(), expected));
    for (std::size_t length = 0; length <= expected.size(); ++length) {
        Reader reader{std::span(expected).first(length)};
        std::uint16_t first = 0;
        std::uint32_t second = 0;
        std::uint64_t third = 0;
        std::int32_t fourth = 0;
        double fifth = 0;
        const bool success = reader.integer(first) && reader.integer(second) && reader.integer(third) &&
                             reader.integer(fourth) && reader.real(fifth);
        CHECK(success == (length == expected.size()));
        if (success) {
            CHECK(first == 0x0123 && second == 0x456789ab && third == 0xcdef0123456789ab && fourth == -2 &&
                  fifth == 1.0);
            CHECK(reader.finished());
        }
    }
    return true;
}

template <class T> bool handlesScalarBounds()
{
    for (const T value : {T(0), T(1), std::numeric_limits<T>::min(), std::numeric_limits<T>::max()}) {
        for (std::size_t limit = 0; limit <= sizeof(T); ++limit) {
            Writer writer(limit);
            writer.integer(value);
            CHECK(writer.valid() == (limit == sizeof(T)));
            CHECK(writer.data().size() <= limit);
            if (writer.valid()) {
                Reader reader(writer.data());
                T decoded = 0;
                CHECK(reader.integer(decoded) && decoded == value && reader.finished());
            }
        }
    }
    return true;
}

} // namespace

int main()
{
    return preservesBigEndianEncoding() && handlesScalarBounds<std::uint8_t>() && handlesScalarBounds<std::int8_t>() &&
                   handlesScalarBounds<std::uint16_t>() && handlesScalarBounds<std::int16_t>() &&
                   handlesScalarBounds<std::uint32_t>() && handlesScalarBounds<std::int32_t>() &&
                   handlesScalarBounds<std::uint64_t>() && handlesScalarBounds<std::int64_t>()
               ? 0
               : 1;
}
