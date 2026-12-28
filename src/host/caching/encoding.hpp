// SPDX-FileCopyrightText: 2026 l4rzy <me@23ro.org>
// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef PAPERBOX_HOST_CACHING_ENCODING_HPP
#define PAPERBOX_HOST_CACHING_ENCODING_HPP

#include "host/caching/cache_file.hpp"
#include <bit>
#include <concepts>
#include <cstring>
#include <limits>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>

namespace paperbox::host::caching::detail {

static_assert(std::endian::native == std::endian::little || std::endian::native == std::endian::big);

// The persisted Qt 6.0 cache contract uses big-endian integers, IEEE doubles,
// and explicit uint32 byte lengths. Keep this codec local to cache persistence.
class Writer {
public:
    explicit Writer(std::size_t limit)
        : m_limit(limit)
    {
    }

    template <std::integral T> void integer(T value)
    {
        using U = std::make_unsigned_t<T>;
        U bits = static_cast<U>(value);
        if constexpr (std::endian::native == std::endian::little)
            bits = std::byteswap(bits);
        raw({ reinterpret_cast<const std::uint8_t*>(&bits), sizeof(bits) });
    }

    void real(double value) { integer(std::bit_cast<std::uint64_t>(value)); }

    void raw(std::span<const std::uint8_t> bytes)
    {
        if (bytes.size() > m_limit - m_bytes.size()) {
            m_valid = false;
            return;
        }
        m_bytes.insert(m_bytes.end(), bytes.begin(), bytes.end());
    }

    void bytes(std::span<const std::uint8_t> value)
    {
        if (value.size() > std::numeric_limits<std::uint32_t>::max()) {
            m_valid = false;
            return;
        }
        integer(static_cast<std::uint32_t>(value.size()));
        raw(value);
    }

    void text(std::string_view value) { bytes({ reinterpret_cast<const std::uint8_t*>(value.data()), value.size() }); }

    bool valid() const { return m_valid; }

    const Bytes& data() const { return m_bytes; }

    Bytes take() { return std::move(m_bytes); }

private:
    std::size_t m_limit;
    bool m_valid = true;
    Bytes m_bytes;
};

class Reader {
public:
    explicit Reader(std::span<const std::uint8_t> bytes)
        : m_bytes(bytes)
    {
    }

    template <std::integral T> bool integer(T& value)
    {
        const auto bytes = raw(sizeof(T));
        if (!m_valid)
            return false;
        using U = std::make_unsigned_t<T>;
        U bits;
        std::memcpy(&bits, bytes.data(), sizeof(bits));
        if constexpr (std::endian::native == std::endian::little)
            bits = std::byteswap(bits);
        value = std::bit_cast<T>(bits);
        return true;
    }

    bool real(double& value)
    {
        std::uint64_t bits = 0;
        if (!integer(bits))
            return false;
        value = std::bit_cast<double>(bits);
        return true;
    }

    std::span<const std::uint8_t> raw(std::size_t count)
    {
        if (count > m_bytes.size()) {
            m_valid = false;
            return { };
        }
        auto result = m_bytes.first(count);
        m_bytes = m_bytes.subspan(count);
        return result;
    }

    bool text(std::string& value, std::size_t limit)
    {
        std::uint32_t count = 0;
        if (!integer(count) || count > limit)
            return false;
        auto bytes = raw(count);
        if (!m_valid)
            return false;
        if (bytes.empty())
            value.clear();
        else
            value.assign(reinterpret_cast<const char*>(bytes.data()), bytes.size());
        return true;
    }

    bool valid() const { return m_valid; }

    bool finished() const { return m_valid && m_bytes.empty(); }

private:
    std::span<const std::uint8_t> m_bytes;
    bool m_valid = true;
};

} // namespace paperbox::host::caching::detail
#endif
