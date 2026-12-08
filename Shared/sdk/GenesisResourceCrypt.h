// ============================================================================
// Project Genesis — Transparent Client Resource Cache Encryption
// ============================================================================
#pragma once

#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

namespace GenesisCrypt
{
    inline constexpr size_t MAGIC_SIZE = 8;
    inline constexpr unsigned char MAGIC[MAGIC_SIZE] = {'G', 'E', 'N', '1', 0x9A, 0x7F, 0x3C, 0xE2};

    inline uint64_t MixBlockKeystream(uint64_t blockIndex) noexcept
    {
        constexpr uint64_t K0 = 0x7F3A91C4E802B5D1ULL;
        constexpr uint64_t K1 = 0xD4B82E671093AC5FULL;
        constexpr uint64_t K2 = 0x39E7C51A84B602FDULL;
        uint64_t z = (blockIndex * 0x9E3779B97F4A7C15ULL) ^ K0;
        z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ULL;
        z ^= K1;
        z = (z ^ (z >> 27)) * 0x94D049BB133111EBULL;
        z ^= K2;
        return z ^ (z >> 31);
    }

    inline bool HasMagic(const void* data, size_t size) noexcept
    {
        return data != nullptr && size >= MAGIC_SIZE && std::memcmp(data, MAGIC, MAGIC_SIZE) == 0;
    }

    inline void XorStreamInPlace(void* data, size_t len, size_t plainOffset) noexcept
    {
        if (!data || len == 0)
            return;
        auto* bytes = static_cast<uint8_t*>(data);
        size_t i = 0;

        // Align to 8-byte block boundary
        while (i < len && ((plainOffset + i) & 7U) != 0)
        {
            const size_t   pos = plainOffset + i;
            const uint64_t ks = MixBlockKeystream(pos >> 3U);
            bytes[i] ^= static_cast<uint8_t>(ks >> ((pos & 7U) * 8U));
            ++i;
        }

        // Fast 8-byte chunks
        while (i + 8 <= len)
        {
            const size_t   pos = plainOffset + i;
            const uint64_t ks = MixBlockKeystream(pos >> 3U);
            for (size_t b = 0; b < 8; ++b)
                bytes[i + b] ^= static_cast<uint8_t>(ks >> (b * 8U));
            i += 8;
        }

        // Trailing bytes
        while (i < len)
        {
            const size_t   pos = plainOffset + i;
            const uint64_t ks = MixBlockKeystream(pos >> 3U);
            bytes[i] ^= static_cast<uint8_t>(ks >> ((pos & 7U) * 8U));
            ++i;
        }
    }

    inline bool DecryptBufferInPlace(std::vector<char>& buf)
    {
        if (!HasMagic(buf.data(), buf.size()))
            return false;
        const size_t plainSize = buf.size() - MAGIC_SIZE;
        if (plainSize > 0)
        {
            std::memmove(buf.data(), buf.data() + MAGIC_SIZE, plainSize);
            XorStreamInPlace(buf.data(), plainSize, 0);
        }
        buf.resize(plainSize);
        return true;
    }

    inline bool DecryptStringInPlace(std::string& buf)
    {
        if (!HasMagic(buf.data(), buf.size()))
            return false;
        const size_t plainSize = buf.size() - MAGIC_SIZE;
        if (plainSize > 0)
        {
            std::memmove(&buf[0], &buf[0] + MAGIC_SIZE, plainSize);
            XorStreamInPlace(&buf[0], plainSize, 0);
        }
        buf.resize(plainSize);
        return true;
    }

    inline std::string HashResourceName(const std::string& name)
    {
        uint64_t h1 = 0xCBF29CE484222325ULL;
        uint64_t h2 = 0x84222325CBF29CE4ULL;
        for (unsigned char c : name)
        {
            if (c >= 'A' && c <= 'Z')
                c = static_cast<unsigned char>(c + 32);
            h1 = (h1 ^ c) * 0x100000001B3ULL;
            h2 = (h2 ^ static_cast<uint64_t>(c + 0x5A)) * 0x9E3779B97F4A7C15ULL;
        }
        h1 = MixBlockKeystream(h1);
        static constexpr char HEX[] = "0123456789abcdef";
        std::string           out = "r_";
        out.reserve(18);
        for (int i = 15; i >= 0; --i)
            out.push_back(HEX[(h1 >> (i * 4)) & 0xF]);
        return out;
    }
}  // namespace GenesisCrypt
