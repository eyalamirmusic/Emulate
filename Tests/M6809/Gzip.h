#pragma once

// A small gzip (RFC 1952) reader for the downloaded test vectors: eacp's Zip
// inflates zlib streams and zip archives but not a bare .gz member. Raw
// deflate (RFC 1951) is decoded with canonical Huffman tables, slowly but
// simply; the vector files are small.

#include <array>
#include <cstdint>
#include <optional>
#include <vector>

namespace M6809Testing::Gzip
{
using Bytes = std::vector<std::uint8_t>;

namespace Detail
{
struct BitReader
{
    explicit BitReader(const Bytes& bytesToUse, std::size_t start)
        : bytes(bytesToUse)
        , position(start)
    {
    }

    int bit()
    {
        if (position >= bytes.size())
        {
            failed = true;
            return 0;
        }

        auto value = (bytes[position] >> bitIndex) & 1;

        if (++bitIndex == 8)
        {
            bitIndex = 0;
            ++position;
        }

        return value;
    }

    int bits(int count)
    {
        auto value = 0;

        for (auto i = 0; i < count; ++i)
            value |= bit() << i;

        return value;
    }

    void alignToByte()
    {
        if (bitIndex != 0)
        {
            bitIndex = 0;
            ++position;
        }
    }

    const Bytes& bytes;
    std::size_t position = 0;
    int bitIndex = 0;
    bool failed = false;
};

// A canonical Huffman code as counts per length and symbols in code order.
struct Huffman
{
    explicit Huffman(const std::vector<int>& lengths)
    {
        for (auto length: lengths)
            ++counts[static_cast<std::size_t>(length)];

        counts[0] = 0;

        auto offsets = std::array<int, 16> {};

        for (auto length = 1; length < 16; ++length)
            offsets[static_cast<std::size_t>(length)] =
                offsets[static_cast<std::size_t>(length - 1)]
                + counts[static_cast<std::size_t>(length - 1)];

        symbols.resize(lengths.size());

        for (auto symbol = 0; symbol < static_cast<int>(lengths.size()); ++symbol)
        {
            auto length = lengths[static_cast<std::size_t>(symbol)];

            if (length != 0)
                symbols[static_cast<std::size_t>(
                    offsets[static_cast<std::size_t>(length)]++)] = symbol;
        }
    }

    int decode(BitReader& reader) const
    {
        auto code = 0;
        auto first = 0;
        auto index = 0;

        for (auto length = 1; length < 16; ++length)
        {
            code |= reader.bit();
            auto count = counts[static_cast<std::size_t>(length)];

            if (code - first < count)
                return symbols[static_cast<std::size_t>(index + code - first)];

            index += count;
            first = (first + count) << 1;
            code <<= 1;

            if (reader.failed)
                break;
        }

        return -1;
    }

    std::array<int, 16> counts {};
    std::vector<int> symbols;
};

constexpr std::array<int, 29> lengthBase {
    3,  4,  5,  6,  7,  8,  9,  10, 11,  13,  15,  17,  19,  23, 27,
    31, 35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258};
constexpr std::array<int, 29> lengthExtra {0, 0, 0, 0, 0, 0, 0, 0, 1, 1,
                                           1, 1, 2, 2, 2, 2, 3, 3, 3, 3,
                                           4, 4, 4, 4, 5, 5, 5, 5, 0};
constexpr std::array<int, 30> distanceBase {
    1,    2,    3,    4,    5,    7,    9,    13,    17,    25,
    33,   49,   65,   97,   129,  193,  257,  385,   513,   769,
    1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577};
constexpr std::array<int, 30> distanceExtra {0, 0, 0,  0,  1,  1,  2,  2,  3,  3,
                                             4, 4, 5,  5,  6,  6,  7,  7,  8,  8,
                                             9, 9, 10, 10, 11, 11, 12, 12, 13, 13};

inline bool inflateBlock(BitReader& reader,
                         Bytes& out,
                         const Huffman& literals,
                         const Huffman& distances)
{
    while (true)
    {
        auto symbol = literals.decode(reader);

        if (symbol < 0 || reader.failed)
            return false;

        if (symbol < 256)
        {
            out.push_back(static_cast<std::uint8_t>(symbol));
            continue;
        }

        if (symbol == 256)
            return true;

        symbol -= 257;

        if (symbol >= 29)
            return false;

        auto index = static_cast<std::size_t>(symbol);
        auto length = lengthBase[index] + reader.bits(lengthExtra[index]);
        auto distanceSymbol = distances.decode(reader);

        if (distanceSymbol < 0 || distanceSymbol >= 30)
            return false;

        auto distanceIndex = static_cast<std::size_t>(distanceSymbol);
        auto distance = static_cast<std::size_t>(
            distanceBase[distanceIndex] + reader.bits(distanceExtra[distanceIndex]));

        if (distance > out.size())
            return false;

        for (auto i = 0; i < length; ++i)
            out.push_back(out[out.size() - distance]);
    }
}

inline bool inflateFixed(BitReader& reader, Bytes& out)
{
    auto lengths = std::vector<int>(288);

    for (auto symbol = 0; symbol < 288; ++symbol)
    {
        auto& length = lengths[static_cast<std::size_t>(symbol)];

        if (symbol < 144)
            length = 8;
        else if (symbol < 256)
            length = 9;
        else if (symbol < 280)
            length = 7;
        else
            length = 8;
    }

    return inflateBlock(
        reader, out, Huffman {lengths}, Huffman {std::vector<int>(30, 5)});
}

inline bool inflateDynamic(BitReader& reader, Bytes& out)
{
    constexpr auto order = std::array<int, 19> {
        16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15};

    auto literalCount = reader.bits(5) + 257;
    auto distanceCount = reader.bits(5) + 1;
    auto codeLengthCount = reader.bits(4) + 4;

    auto codeLengths = std::vector<int>(19);

    for (auto i = 0; i < codeLengthCount; ++i)
        codeLengths[static_cast<std::size_t>(order[static_cast<std::size_t>(i)])] =
            reader.bits(3);

    auto codeLengthCode = Huffman {codeLengths};
    auto lengths = std::vector<int>();

    while (static_cast<int>(lengths.size()) < literalCount + distanceCount)
    {
        auto symbol = codeLengthCode.decode(reader);

        if (symbol < 0 || reader.failed)
            return false;

        if (symbol < 16)
        {
            lengths.push_back(symbol);
            continue;
        }

        auto repeat = 0;
        auto value = 0;

        if (symbol == 16)
        {
            if (lengths.empty())
                return false;

            value = lengths.back();
            repeat = 3 + reader.bits(2);
        }
        else if (symbol == 17)
        {
            repeat = 3 + reader.bits(3);
        }
        else
        {
            repeat = 11 + reader.bits(7);
        }

        lengths.insert(lengths.end(), static_cast<std::size_t>(repeat), value);
    }

    auto split = lengths.begin() + literalCount;
    auto literals = Huffman {std::vector<int>(lengths.begin(), split)};
    auto distances = Huffman {std::vector<int>(split, lengths.end())};
    return inflateBlock(reader, out, literals, distances);
}
} // namespace Detail

// The data of the first member of a gzip file, nullopt if it is malformed.
inline std::optional<Bytes> decompress(const Bytes& file)
{
    constexpr auto headerSize = std::size_t {10};
    constexpr auto extraFlag = 0x04;
    constexpr auto nameFlag = 0x08;
    constexpr auto commentFlag = 0x10;
    constexpr auto headerCrcFlag = 0x02;

    if (file.size() < headerSize || file[0] != 0x1F || file[1] != 0x8B
        || file[2] != 8)
        return std::nullopt;

    auto flags = file[3];
    auto position = headerSize;

    auto skipString = [&]
    {
        while (position < file.size() && file[position] != 0)
            ++position;

        ++position;
    };

    if ((flags & extraFlag) != 0 && position + 2 <= file.size())
        position +=
            2 + static_cast<std::size_t>(file[position] | (file[position + 1] << 8));

    if ((flags & nameFlag) != 0)
        skipString();

    if ((flags & commentFlag) != 0)
        skipString();

    if ((flags & headerCrcFlag) != 0)
        position += 2;

    auto reader = Detail::BitReader {file, position};
    auto out = Bytes {};
    auto last = false;

    while (!last)
    {
        last = reader.bit() != 0;
        auto type = reader.bits(2);
        auto ok = false;

        if (type == 0)
        {
            reader.alignToByte();
            auto at = reader.position;

            if (at + 4 > file.size())
                return std::nullopt;

            auto length = static_cast<std::size_t>(file[at] | (file[at + 1] << 8));
            at += 4;

            if (at + length > file.size())
                return std::nullopt;

            out.insert(out.end(),
                       file.begin() + static_cast<std::ptrdiff_t>(at),
                       file.begin() + static_cast<std::ptrdiff_t>(at + length));
            reader.position = at + length;
            ok = true;
        }
        else if (type == 1)
        {
            ok = Detail::inflateFixed(reader, out);
        }
        else if (type == 2)
        {
            ok = Detail::inflateDynamic(reader, out);
        }

        if (!ok || reader.failed)
            return std::nullopt;
    }

    return out;
}
} // namespace M6809Testing::Gzip
