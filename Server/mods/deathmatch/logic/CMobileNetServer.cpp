// [PROJECT: GENESIS] Open-source UDP transport server for Genesis-Android (MTA Neon 0x0030)
#include "StdInc.h"
#include "CMobileNetServer.h"
#include "CGame.h"
#include "CLogger.h"

#include <algorithm>
#include <array>
#include <bitset>
#include <chrono>
#include <cstdint>
#include <cstring>
#include <deque>
#include <map>
#include <mutex>
#include <numeric>
#include <optional>
#include <random>
#include <stdexcept>
#include <string>
#include <tuple>
#include <unordered_map>
#include <vector>

#ifdef WIN32
    #include <winsock2.h>
    #include <ws2tcpip.h>
    using SocketHandle = SOCKET;
    #define INVALID_SOCK INVALID_SOCKET
#else
    #include <arpa/inet.h>
    #include <cerrno>
    #include <fcntl.h>
    #include <netinet/in.h>
    #include <sys/socket.h>
    #include <unistd.h>
    using SocketHandle = int;
    #define INVALID_SOCK (-1)
#endif

namespace
{
using Bytes = std::vector<std::uint8_t>;
using Block16 = std::array<std::uint8_t, 16>;

constexpr Block16 OfflineMagic{
    0x00, 0xff, 0x00, 0xff, 0xfe, 0xfe, 0xfe, 0xfe,
    0xfd, 0xfd, 0xfd, 0xfd, 0x78, 0x56, 0x34, 0x17,
};

constexpr std::size_t ChunkBytes = 1000;
constexpr std::size_t MaxDatagram = 2048;
constexpr std::size_t MaxRecords = 256;
constexpr std::uint16_t MaxPayloadBits = 11928;
constexpr std::size_t MaxAssemblyBytes = 16 * 1024 * 1024;
constexpr std::size_t MaxPending = 2048;

std::uint64_t NowMs()
{
    return static_cast<std::uint64_t>(
        std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now().time_since_epoch())
            .count());
}

void AppendLE(Bytes& bytes, std::uint64_t value, unsigned count)
{
    for (unsigned i = 0; i < count; ++i)
        bytes.push_back(static_cast<std::uint8_t>(value >> (i * 8)));
}

// ---------------------------------------------------------------------------
// MtaCipher (exact match to Genesis-Android MtaCipher.cpp)
// ---------------------------------------------------------------------------
class MtaCipher
{
public:
    static std::optional<MtaCipher> Create(const std::uint8_t* key, std::size_t keyLen)
    {
        if (keyLen > 64)
            return std::nullopt;
        MtaCipher cipher;
        std::iota(cipher.table_.begin(), cipher.table_.end(), std::uint8_t{0});
        if (keyLen > 0)
        {
            std::uint8_t cursor = 0;
            for (std::size_t i = 0; i < 256; ++i)
            {
                cursor = static_cast<std::uint8_t>(cursor + cipher.table_[i] + key[i % keyLen]);
                std::swap(cipher.table_[i], cipher.table_[cursor]);
            }
            cursor = 0;
            for (std::size_t i = 0; i < 1000; ++i)
            {
                const auto index = i & 255;
                cursor = static_cast<std::uint8_t>(cursor + cipher.table_[index]);
                std::swap(cipher.table_[index], cipher.table_[cursor]);
            }
        }
        return cipher;
    }

    static std::uint16_t Checksum(const std::uint8_t* data, std::size_t len)
    {
        std::uint16_t crc = 0;
        for (std::size_t k = 0; k < len; ++k)
        {
            crc ^= static_cast<std::uint16_t>(data[k]) << 8;
            for (int bit = 0; bit < 8; ++bit)
                crc = static_cast<std::uint16_t>((crc << 1) ^ ((crc & 0x8000) ? 0x1021 : 0));
        }
        return crc;
    }

    Bytes Transform(const std::uint8_t* data, std::size_t len, std::uint8_t selector) const
    {
        Bytes result(len);
        for (std::size_t i = 0; i < len; ++i)
        {
            const auto cell = table_[i & 255];
            selector = static_cast<std::uint8_t>(selector + cell);
            result[i] = data[i] ^ table_[static_cast<std::uint8_t>(cell + table_[selector])];
        }
        return result;
    }

    Bytes Seal(const Bytes& plain, std::uint8_t selector) const
    {
        Bytes result = Transform(plain.data(), plain.size(), selector);
        const auto crc = Checksum(result.data(), result.size());
        result.insert(result.begin(), {static_cast<std::uint8_t>(crc), static_cast<std::uint8_t>(crc >> 8), selector});
        return result;
    }

    bool Open(const std::uint8_t* datagram, std::size_t len, Bytes& outPlain) const
    {
        if (len < 3 || len > 65507)
            return false;
        const auto crc = static_cast<std::uint16_t>(datagram[0] | (datagram[1] << 8));
        if (Checksum(datagram + 3, len - 3) != crc)
            return false;
        outPlain = Transform(datagram + 3, len - 3, datagram[2]);
        return true;
    }

private:
    std::array<std::uint8_t, 256> table_{};
};

// ---------------------------------------------------------------------------
// MtaReliabilityCodec (exact match to Genesis-Android MtaReliabilityCodec.cpp)
// ---------------------------------------------------------------------------
struct AckRange
{
    std::uint32_t first{};
    std::uint32_t last{};
};

struct SplitInfo
{
    std::uint16_t id{};
    std::uint32_t index{};
    std::uint32_t count{};
};

struct ReliableMessage
{
    std::uint32_t            number{};
    std::uint8_t             reliability = 2;
    std::uint8_t             channel{};
    std::uint32_t            order{};
    std::optional<SplitInfo> split;
    std::uint32_t            bitLength{};
    Bytes                    payload;
};

struct ReliableFrame
{
    std::optional<std::uint64_t> ackTime;
    std::vector<AckRange>        acknowledgments;
    std::optional<std::uint64_t> remoteTime;
    std::vector<ReliableMessage> messages;
};

bool HasOrdering(std::uint8_t reliability)
{
    return reliability == 1 || reliability == 3 || reliability == 4;
}

struct BitWriter
{
    Bytes       data;
    std::size_t offset = 0;

    void Bit(bool value)
    {
        if (offset >= MaxDatagram * 8)
            throw std::runtime_error("Frame exceeds datagram limit");
        if ((offset & 7) == 0)
            data.push_back(0);
        if (value)
            data.back() |= static_cast<std::uint8_t>(0x80 >> (offset & 7));
        ++offset;
    }

    void Small(std::uint64_t value, unsigned bits)
    {
        for (unsigned bit = bits; bit > 0; --bit)
            Bit(((value >> (bit - 1)) & 1) != 0);
    }

    void Integer(std::uint64_t value, unsigned bytes)
    {
        for (unsigned index = 0; index < bytes; ++index)
            Small((value >> (index * 8)) & 255, 8);
    }

    void Compressed(std::uint32_t value, unsigned bytes)
    {
        for (unsigned index = bytes; index > 1; --index)
        {
            const bool zero = (value >> ((index - 1) * 8)) == 0;
            Bit(zero);
            if (!zero)
            {
                Integer(value, index);
                return;
            }
        }
        const bool nibble = value < 16;
        Bit(nibble);
        Small(value, nibble ? 4 : 8);
    }

    void Align()
    {
        while (offset & 7)
            Bit(false);
    }
};

struct BitReader
{
    const std::uint8_t* data = nullptr;
    std::size_t         size = 0;
    std::size_t         offset = 0;

    std::size_t Remaining() const { return size * 8 - offset; }

    bool Bit()
    {
        if (!Remaining())
            throw std::runtime_error("Truncated bit field");
        const bool value = (data[offset >> 3] & (0x80 >> (offset & 7))) != 0;
        ++offset;
        return value;
    }

    std::uint64_t Small(unsigned bits)
    {
        std::uint64_t value = 0;
        for (unsigned bit = 0; bit < bits; ++bit)
            value = (value << 1) | (Bit() ? 1 : 0);
        return value;
    }

    std::uint64_t Integer(unsigned bytes)
    {
        std::uint64_t value = 0;
        for (unsigned index = 0; index < bytes; ++index)
            value |= Small(8) << (index * 8);
        return value;
    }

    std::uint32_t Compressed(unsigned bytes)
    {
        for (unsigned index = bytes; index > 1; --index)
        {
            if (!Bit())
                return static_cast<std::uint32_t>(Integer(index));
        }
        return static_cast<std::uint32_t>(Small(Bit() ? 4 : 8));
    }

    void Align() { offset = (offset + 7) & ~std::size_t{7}; }
};

bool EncodeFrame(const ReliableFrame& frame, Bytes& outBytes)
{
    BitWriter writer;
    try
    {
        if (frame.acknowledgments.size() > MaxRecords || frame.messages.size() > MaxRecords)
            return false;
        if (!frame.ackTime && !frame.acknowledgments.empty())
            return false;
        writer.Bit(frame.ackTime.has_value());
        if (frame.ackTime)
        {
            writer.Integer(*frame.ackTime, 8);
            writer.Compressed(static_cast<std::uint32_t>(frame.acknowledgments.size()), 2);
            for (const auto& range : frame.acknowledgments)
            {
                if (range.last < range.first)
                    return false;
                writer.Bit(range.first == range.last);
                writer.Integer(range.first, 4);
                if (range.first != range.last)
                    writer.Integer(range.last, 4);
            }
        }
        writer.Bit(frame.remoteTime.has_value());
        if (frame.remoteTime)
            writer.Integer(*frame.remoteTime, 8);
        for (const auto& message : frame.messages)
        {
            if (message.reliability > 4 || message.channel > 31 || message.bitLength == 0 || message.bitLength > MaxPayloadBits ||
                message.payload.size() != (message.bitLength + 7u) / 8u)
                return false;
            writer.Integer(message.number, 4);
            writer.Small(message.reliability, 3);
            if (HasOrdering(message.reliability))
            {
                writer.Small(message.channel, 5);
                writer.Integer(message.order, 4);
            }
            writer.Bit(message.split.has_value());
            if (message.split)
            {
                const auto& split = *message.split;
                if (split.count == 0 || split.count > 16384 || split.index >= split.count)
                    return false;
                writer.Integer(split.id, 2);
                writer.Compressed(split.index, 4);
                writer.Compressed(split.count, 4);
            }
            writer.Compressed(message.bitLength, 2);
            writer.Align();
            for (const auto byte : message.payload)
                writer.Small(byte, 8);
        }
        outBytes = std::move(writer.data);
        return true;
    }
    catch (...)
    {
        return false;
    }
}

bool DecodeFrame(const Bytes& bytes, ReliableFrame& frame)
{
    if (bytes.empty() || bytes.size() > MaxDatagram)
        return false;
    BitReader reader{bytes.data(), bytes.size(), 0};
    try
    {
        if (reader.Bit())
        {
            frame.ackTime = reader.Integer(8);
            const auto count = reader.Compressed(2);
            if (count > MaxRecords)
                return false;
            for (std::uint32_t index = 0; index < count; ++index)
            {
                const bool single = reader.Bit();
                AckRange   range;
                range.first = static_cast<std::uint32_t>(reader.Integer(4));
                range.last = single ? range.first : static_cast<std::uint32_t>(reader.Integer(4));
                if (range.last < range.first)
                    return false;
                frame.acknowledgments.push_back(range);
            }
        }
        if (!reader.Remaining())
            return true;
        if (reader.Bit())
            frame.remoteTime = reader.Integer(8);
        while (reader.Remaining() >= 8)
        {
            if (frame.messages.size() >= MaxRecords)
                return false;
            ReliableMessage message;
            message.number = static_cast<std::uint32_t>(reader.Integer(4));
            message.reliability = static_cast<std::uint8_t>(reader.Small(3));
            if (message.reliability > 4)
                return false;
            if (HasOrdering(message.reliability))
            {
                message.channel = static_cast<std::uint8_t>(reader.Small(5));
                message.order = static_cast<std::uint32_t>(reader.Integer(4));
            }
            if (reader.Bit())
            {
                SplitInfo split;
                split.id = static_cast<std::uint16_t>(reader.Integer(2));
                split.index = reader.Compressed(4);
                split.count = reader.Compressed(4);
                if (split.count == 0 || split.count > 16384 || split.index >= split.count)
                    return false;
                message.split = split;
            }
            message.bitLength = reader.Compressed(2);
            if (!message.bitLength || message.bitLength > MaxPayloadBits)
                return false;
            reader.Align();
            const auto size = (message.bitLength + 7u) / 8u;
            if (reader.Remaining() < size * 8)
                return false;
            const auto offsetBytes = reader.offset >> 3;
            message.payload.assign(bytes.begin() + offsetBytes, bytes.begin() + offsetBytes + size);
            reader.offset += size * 8;
            frame.messages.push_back(std::move(message));
        }
        return true;
    }
    catch (...)
    {
        return false;
    }
}

// ---------------------------------------------------------------------------
// Session State
// ---------------------------------------------------------------------------
struct AddrKey
{
    std::uint32_t ipNetOrder{};
    std::uint16_t portNetOrder{};

    bool operator==(const AddrKey& o) const { return ipNetOrder == o.ipNetOrder && portNetOrder == o.portNetOrder; }
};

struct AddrKeyHash
{
    std::size_t operator()(const AddrKey& k) const
    {
        return (static_cast<std::size_t>(k.ipNetOrder) << 16) ^ k.portNetOrder;
    }
};

struct MobileSession
{
    struct Pending
    {
        ReliableMessage message;
        std::uint64_t   sent{};
        std::uint64_t   firstSent{};
    };
    struct SplitGroup
    {
        std::uint32_t                      count{};
        std::map<std::uint32_t, ReliableMessage> parts;
        std::size_t                        bytes{};
        std::uint64_t                      created{};
    };

    AddrKey                    addr;
    sockaddr_in                sockAddr{};
    NetServerPlayerID          playerId;
    std::string                ipStr;
    std::uint16_t              portHost{};
    std::optional<MtaCipher>   cipher;
    bool                       connected = false;
    bool                       joinEmitted = false;
    bool                       closed = false;

    std::uint8_t               selector{};
    std::uint16_t              splitId{};
    std::uint32_t              nextMessage{};
    std::array<std::uint32_t, 32> nextOrder{}, nextSequence{}, expectedOrder{}, newestSequence{};
    std::array<bool, 32>       hasSequence{};
    std::map<std::uint32_t, Pending> pending;
    std::array<std::map<std::uint32_t, ReliableMessage>, 32> ordered;
    std::map<std::tuple<std::uint16_t, std::uint8_t, std::uint32_t, std::uint8_t>, SplitGroup> groups;
    std::size_t                assemblyBytes{}, orderedBytes{};
    std::optional<std::uint32_t> highestReceived;
    std::bitset<65536>         received;
    std::uint64_t              lastReceive{};
    std::uint64_t              lastPing{};
    std::uint32_t              ping{};
    std::uint64_t              bytesSent{};
    std::uint64_t              bytesReceived{};
    std::uint32_t              packetsSent{};
    std::uint32_t              packetsReceived{};
};

struct ServerState
{
    std::mutex                                          mutex;
    SocketHandle                                        sock = INVALID_SOCK;
    bool                                                running = false;
    unsigned short                                      listenPort = 30123;
    std::uint32_t                                       nextSessionId = 1;
    std::unordered_map<AddrKey, std::shared_ptr<MobileSession>, AddrKeyHash> byAddr;
    std::unordered_map<std::uint32_t, std::shared_ptr<MobileSession>>        bySyntheticAddr;
    std::mt19937                                        rng{std::random_device{}()};
};

ServerState g_mobile;

void SendRawDatagram(const sockaddr_in& to, const Bytes& data)
{
    if (g_mobile.sock == INVALID_SOCK || data.empty())
        return;
    sendto(g_mobile.sock, reinterpret_cast<const char*>(data.data()), static_cast<int>(data.size()), 0,
           reinterpret_cast<const sockaddr*>(&to), sizeof(to));
}

bool SendSealed(MobileSession& s, const Bytes& plain)
{
    if (!s.cipher)
        return false;
    const Bytes sealed = s.cipher->Seal(plain, s.selector++);
    SendRawDatagram(s.sockAddr, sealed);
    s.bytesSent += sealed.size();
    s.packetsSent += 1;
    return true;
}

bool SendFrame(MobileSession& s, const ReliableFrame& frame)
{
    Bytes encoded;
    if (!EncodeFrame(frame, encoded))
        return false;
    return SendSealed(s, encoded);
}

bool SendReliableMessage(MobileSession& s, const std::uint8_t* data, std::size_t byteLen, std::size_t bitLen,
                         std::uint8_t reliability, std::uint8_t channel)
{
    if (!s.cipher || !bitLen || byteLen == 0 || reliability > 4 || channel > 31 || byteLen > MaxAssemblyBytes)
        return false;

    const auto count = (byteLen + ChunkBytes - 1) / ChunkBytes;
    if (count > 16384 || s.pending.size() + count > MaxPending)
        return false;
    if (count > 1 && reliability < 2)
        reliability = (reliability == 0) ? 2 : 4;

    std::uint32_t order = 0;
    if (reliability == 3)
        order = s.nextOrder[channel]++;
    else if (reliability == 1 || reliability == 4)
        order = s.nextSequence[channel]++;

    const std::uint16_t group = (count > 1) ? s.splitId++ : std::uint16_t{0};
    const auto          now = NowMs();

    for (std::size_t index = 0, offset = 0; offset < byteLen; ++index)
    {
        ReliableMessage msg;
        msg.number = s.nextMessage++;
        msg.reliability = reliability;
        msg.channel = channel;
        msg.order = order;
        const auto length = std::min(ChunkBytes, byteLen - offset);
        msg.payload.assign(data + offset, data + offset + length);
        msg.bitLength = static_cast<std::uint32_t>(std::min<std::size_t>(bitLen - offset * 8, length * 8));
        if (count > 1)
            msg.split = SplitInfo{group, static_cast<std::uint32_t>(index), static_cast<std::uint32_t>(count)};
        if (reliability >= 2)
            s.pending.emplace(msg.number, MobileSession::Pending{msg, now, now});

        ReliableFrame frame;
        frame.remoteTime = now;
        frame.messages.push_back(std::move(msg));
        if (!SendFrame(s, frame))
            return false;
        offset += length;
    }
    return true;
}

bool IsDuplicate(MobileSession& s, std::uint32_t number)
{
    if (!s.highestReceived)
    {
        s.highestReceived = number;
        s.received.set(0);
        return false;
    }
    const auto forward = static_cast<std::int32_t>(number - *s.highestReceived);
    if (forward > 0)
    {
        if (static_cast<std::size_t>(forward) >= s.received.size())
            s.received.reset();
        else
            s.received <<= static_cast<std::size_t>(forward);
        s.highestReceived = number;
        s.received.set(0);
        return false;
    }
    const auto behind = *s.highestReceived - number;
    if (behind >= s.received.size() || s.received[behind])
        return true;
    s.received.set(behind);
    return false;
}

struct DispatchedPacket
{
    NetServerPlayerID playerId;
    unsigned char     ucPacketId;
    Bytes             payload;
    std::uint32_t     ping = 0;
};

void DeliverMessage(MobileSession& s, ReliableMessage msg, std::vector<DispatchedPacket>& outPackets)
{
    if (msg.payload.empty() || msg.bitLength < 8)
        return;
    const auto id = msg.payload[0];

    if (id == 4) // ID_CONNECTION_REQUEST
    {
        CLogger::LogPrintf("Mobile Neon: ID_CONNECTION_REQUEST from %s:%u\n", s.ipStr.c_str(), s.portHost);
        Bytes accept(15, 0);
        accept[0] = 14; // ID_CONNECTION_REQUEST_ACCEPTED
        std::memcpy(&accept[1], &s.addr.ipNetOrder, 4);
        std::memcpy(&accept[5], &s.addr.portNetOrder, 2);
        // Server endpoint placeholder in [9..14]
        std::uint16_t srvPortNet = htons(g_mobile.listenPort);
        std::memcpy(&accept[13], &srvPortNet, 2);
        SendReliableMessage(s, accept.data(), accept.size(), accept.size() * 8, 3, 0);
    }
    else if (id == 17) // ID_NEW_INCOMING_CONNECTION
    {
        CLogger::LogPrintf("Mobile Neon: ID_NEW_INCOMING_CONNECTION from %s:%u\n", s.ipStr.c_str(), s.portHost);
        s.connected = true;
        if (!s.joinEmitted)
        {
            s.joinEmitted = true;
            outPackets.push_back({s.playerId, PACKET_ID_PLAYER_JOIN, {}});
        }
    }
    else if (id == 0 && msg.payload.size() >= 9) // Ping
    {
        Bytes pong{3};
        pong.insert(pong.end(), msg.payload.begin() + 1, msg.payload.begin() + 9);
        AppendLE(pong, NowMs(), 8);
        SendReliableMessage(s, pong.data(), pong.size(), pong.size() * 8, 0, 0);
    }
    else if (id == 3 && msg.payload.size() >= 17) // Pong
    {
        std::uint64_t sentTime = 0;
        for (int i = 0; i < 8; ++i)
            sentTime |= static_cast<std::uint64_t>(msg.payload[1 + i]) << (i * 8);
        const auto now = NowMs();
        if (now >= sentTime && now - sentTime <= 10000)
            s.ping = static_cast<std::uint32_t>(now - sentTime);
    }
    else if (id == 19) // ID_DISCONNECTION_NOTIFICATION
    {
        if (s.joinEmitted && !s.closed)
        {
            s.closed = true;
            outPackets.push_back({s.playerId, PACKET_ID_PLAYER_QUIT, {}});
        }
    }
    else if (id >= 99) // RID_USER_PACKET_ENUM + ePacketID
    {
        const unsigned char ucPacketId = static_cast<unsigned char>(id - 99);
        if (ucPacketId == PACKET_ID_PLAYER_JOINDATA || ucPacketId == PACKET_ID_MTA_RESERVED_13)
            CLogger::LogPrintf("Mobile Neon: rx game packet %u (%zu bytes) from %s:%u\n", ucPacketId, msg.payload.size(), s.ipStr.c_str(), s.portHost);
        Bytes body;
        if (msg.payload.size() > 1)
            body.assign(msg.payload.begin() + 1, msg.payload.end());
        outPackets.push_back({s.playerId, ucPacketId, std::move(body), s.ping});
    }
}

void OrderedDeliver(MobileSession& s, ReliableMessage msg, std::vector<DispatchedPacket>& outPackets)
{
    const auto channel = msg.channel;
    if (msg.reliability == 3)
    {
        const auto diff = static_cast<std::int32_t>(msg.order - s.expectedOrder[channel]);
        if (diff < 0)
            return;
        if (diff > 0)
        {
            auto& queue = s.ordered[channel];
            if (queue.count(msg.order))
                return;
            if (queue.size() >= 2048 || s.orderedBytes + msg.payload.size() > MaxAssemblyBytes)
                return;
            s.orderedBytes += msg.payload.size();
            queue.emplace(msg.order, std::move(msg));
            return;
        }
        DeliverMessage(s, std::move(msg), outPackets);
        ++s.expectedOrder[channel];
        auto& queue = s.ordered[channel];
        while (!s.closed)
        {
            auto it = queue.find(s.expectedOrder[channel]);
            if (it == queue.end())
                break;
            auto next = std::move(it->second);
            s.orderedBytes -= next.payload.size();
            queue.erase(it);
            DeliverMessage(s, std::move(next), outPackets);
            ++s.expectedOrder[channel];
        }
    }
    else if (msg.reliability == 1 || msg.reliability == 4)
    {
        if (s.hasSequence[channel] && static_cast<std::int32_t>(msg.order - s.newestSequence[channel]) <= 0)
            return;
        s.hasSequence[channel] = true;
        s.newestSequence[channel] = msg.order;
        for (auto it = s.groups.begin(); it != s.groups.end();)
        {
            const auto& [gid, grel, gorder, gchan] = it->first;
            (void)gid;
            if (gchan == channel && (grel == 1 || grel == 4) && static_cast<std::int32_t>(gorder - msg.order) <= 0)
            {
                s.assemblyBytes -= it->second.bytes;
                it = s.groups.erase(it);
            }
            else
            {
                ++it;
            }
        }
        DeliverMessage(s, std::move(msg), outPackets);
    }
    else
    {
        DeliverMessage(s, std::move(msg), outPackets);
    }
}

void HandleIncomingMessage(MobileSession& s, ReliableMessage msg, std::vector<DispatchedPacket>& outPackets)
{
    if (IsDuplicate(s, msg.number))
        return;
    if ((msg.reliability == 1 || msg.reliability == 4) && s.hasSequence[msg.channel] &&
        static_cast<std::int32_t>(msg.order - s.newestSequence[msg.channel]) <= 0)
        return;
    if (!msg.split)
    {
        OrderedDeliver(s, std::move(msg), outPackets);
        return;
    }

    const auto split = *msg.split;
    const auto identity = std::make_tuple(split.id, msg.reliability, msg.order, msg.channel);
    auto       it = s.groups.find(identity);
    if (it == s.groups.end())
    {
        if (s.groups.size() >= 64)
            return;
        it = s.groups.emplace(identity, MobileSession::SplitGroup{split.count, {}, 0, NowMs()}).first;
    }
    auto& group = it->second;
    if (group.count != split.count || group.parts.count(split.index))
        return;
    if ((split.index + 1 < split.count && (msg.bitLength & 7)) || s.assemblyBytes + msg.payload.size() > MaxAssemblyBytes)
        return;

    s.assemblyBytes += msg.payload.size();
    group.bytes += msg.payload.size();
    group.parts.emplace(split.index, std::move(msg));
    if (group.parts.size() != group.count)
        return;

    ReliableMessage complete = group.parts.begin()->second;
    complete.payload.clear();
    complete.bitLength = 0;
    complete.split.reset();
    complete.payload.reserve(group.bytes);
    for (auto& [idx, part] : group.parts)
    {
        (void)idx;
        complete.payload.insert(complete.payload.end(), part.payload.begin(), part.payload.end());
        complete.bitLength += part.bitLength;
    }
    s.assemblyBytes -= group.bytes;
    s.groups.erase(it);
    OrderedDeliver(s, std::move(complete), outPackets);
}

void HandleOpenRequest(const sockaddr_in& from, const AddrKey& key, const std::uint8_t* data, std::size_t len)
{
    char ipBuf[INET_ADDRSTRLEN] = {};
    inet_ntop(AF_INET, &from.sin_addr, ipBuf, sizeof(ipBuf));
    const unsigned short srcPort = ntohs(from.sin_port);

    if (len != 51 || data[0] != 0x09 || data[1] != 0x04 || data[50] != 0xde)
    {
        CLogger::LogPrintf("Mobile Neon: OPEN51 rejected from %s:%u (invalid header/len=%zu)\n", ipBuf, srcPort, len);
        return;
    }
    if (!std::equal(OfflineMagic.begin(), OfflineMagic.end(), data + 18))
    {
        CLogger::LogPrintf("Mobile Neon: OPEN51 rejected from %s:%u (magic mismatch)\n", ipBuf, srcPort);
        return;
    }

    auto existing = g_mobile.byAddr.find(key);
    if (existing != g_mobile.byAddr.end())
    {
        g_mobile.bySyntheticAddr.erase(existing->second->playerId.GetBinaryAddress());
        g_mobile.byAddr.erase(existing);
    }

    auto session = std::make_shared<MobileSession>();
    session->addr = key;
    session->sockAddr = from;
    session->ipStr = ipBuf;
    session->portHost = srcPort;

    const std::uint32_t synthId = 0xFE000000u | (g_mobile.nextSessionId++ & 0x00FFFFFFu);
    if (g_mobile.nextSessionId == 0)
        g_mobile.nextSessionId = 1;
    session->playerId = NetServerPlayerID(synthId, session->portHost);
    session->lastReceive = NowMs();
    session->lastPing = session->lastReceive;

    std::array<std::uint8_t, 16> cipherKey{};
    for (auto& b : cipherKey)
        b = static_cast<std::uint8_t>(g_mobile.rng() & 0xFF);
    session->selector = static_cast<std::uint8_t>(g_mobile.rng() & 0xFF);
    session->cipher = MtaCipher::Create(cipherKey.data(), cipherKey.size());
    if (!session->cipher)
        return;

    g_mobile.byAddr[key] = session;
    g_mobile.bySyntheticAddr[synthId] = session;

    // Build OPEN_REPLY (exact layout expected by MtaOfflineCodec::ParseOpenReply)
    Bytes reply;
    reply.reserve(58);
    reply.push_back(0x0a);
    reply.insert(reply.end(), OfflineMagic.begin(), OfflineMagic.end());
    reply.insert(reply.end(), data + 2, data + 18); // echo client nonce as opaqueBlock
    reply.push_back(0xed);                          // ExtensionMarker
    reply.push_back(0x80);
    reply.push_back(0x01);
    reply.push_back(0x01); // cipher selected = true
    reply.push_back(0x6e);
    reply.push_back(static_cast<std::uint8_t>(cipherKey.size()));
    reply.insert(reply.end(), cipherKey.begin(), cipherKey.end());
    reply.push_back(0x1a);
    reply.push_back(0x00); // empty prefix
    reply.push_back(0xde); // Terminator

    SendRawDatagram(from, reply);
    CLogger::LogPrintf("Mobile Neon: OPEN51 accepted from %s:%u\n", session->ipStr.c_str(), session->portHost);
}

} // namespace

bool CMobileNetServer::Start(unsigned short usPort)
{
    std::lock_guard<std::mutex> lock(g_mobile.mutex);
    if (g_mobile.running)
        return true;

    SocketHandle sock = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (sock == INVALID_SOCK)
    {
        CLogger::LogPrintf("Mobile Neon transport: socket() failed\n");
        return false;
    }

    int reuse = 1;
    setsockopt(sock, SOL_SOCKET, SO_REUSEADDR, reinterpret_cast<const char*>(&reuse), sizeof(reuse));

#ifdef WIN32
    u_long mode = 1;
    ioctlsocket(sock, FIONBIO, &mode);
#else
    int flags = fcntl(sock, F_GETFL, 0);
    if (flags >= 0)
        fcntl(sock, F_SETFL, flags | O_NONBLOCK);
#endif

    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_ANY);
    addr.sin_port = htons(usPort);

    if (bind(sock, reinterpret_cast<const sockaddr*>(&addr), sizeof(addr)) != 0)
    {
#ifdef WIN32
        closesocket(sock);
#else
        close(sock);
#endif
        CLogger::LogPrintf("Mobile Neon transport: failed to bind UDP port %u\n", usPort);
        return false;
    }

    g_mobile.sock = sock;
    g_mobile.listenPort = usPort;
    g_mobile.running = true;
    CLogger::LogPrintf("Mobile Neon transport listening on UDP port %u\n", usPort);
    return true;
}

void CMobileNetServer::Stop()
{
    std::lock_guard<std::mutex> lock(g_mobile.mutex);
    if (g_mobile.sock != INVALID_SOCK)
    {
#ifdef WIN32
        closesocket(g_mobile.sock);
#else
        close(g_mobile.sock);
#endif
        g_mobile.sock = INVALID_SOCK;
    }
    g_mobile.byAddr.clear();
    g_mobile.bySyntheticAddr.clear();
    g_mobile.running = false;
}

bool CMobileNetServer::IsRunning()
{
    std::lock_guard<std::mutex> lock(g_mobile.mutex);
    return g_mobile.running;
}

void CMobileNetServer::DoPulse()
{
    std::vector<DispatchedPacket> toDispatch;

    {
        std::lock_guard<std::mutex> lock(g_mobile.mutex);
        if (!g_mobile.running || g_mobile.sock == INVALID_SOCK)
            return;

        std::uint8_t buf[4096];
        for (int iter = 0; iter < 64; ++iter)
        {
            sockaddr_in from{};
#ifdef WIN32
            int fromLen = sizeof(from);
#else
            socklen_t fromLen = sizeof(from);
#endif
            int n = recvfrom(g_mobile.sock, reinterpret_cast<char*>(buf), sizeof(buf), 0,
                             reinterpret_cast<sockaddr*>(&from), &fromLen);
            if (n <= 0)
                break;

            const AddrKey key{from.sin_addr.s_addr, from.sin_port};
            if (n == 51 && buf[0] == 0x09 && buf[1] == 0x04)
            {
                HandleOpenRequest(from, key, buf, static_cast<std::size_t>(n));
                continue;
            }

            auto it = g_mobile.byAddr.find(key);
            if (it == g_mobile.byAddr.end())
                continue;
            auto session = it->second;
            if (session->closed || !session->cipher)
                continue;

            session->bytesReceived += static_cast<std::size_t>(n);
            session->packetsReceived += 1;

            Bytes plain;
            if (!session->cipher->Open(buf, static_cast<std::size_t>(n), plain))
                continue;

            session->lastReceive = NowMs();

            // Client clock keepalive (0x26 + OfflineMagic + ...)
            if (plain.size() >= 18 && plain[0] == 0x26 &&
                std::equal(OfflineMagic.begin(), OfflineMagic.end(), plain.begin() + 1))
            {
                Bytes pong{0x26};
                pong.insert(pong.end(), OfflineMagic.begin(), OfflineMagic.end());
                pong.push_back(1);
                AppendLE(pong, NowMs(), 4);
                SendSealed(*session, pong);
                continue;
            }

            ReliableFrame frame;
            if (!DecodeFrame(plain, frame))
                continue;

            for (const auto& range : frame.acknowledgments)
            {
                auto p = session->pending.lower_bound(range.first);
                while (p != session->pending.end() && p->first <= range.last)
                    p = session->pending.erase(p);
            }

            ReliableFrame ack;
            ack.ackTime = frame.remoteTime.value_or(0);
            for (const auto& m : frame.messages)
            {
                if (m.reliability >= 2)
                    ack.acknowledgments.push_back({m.number, m.number});
            }
            if (!ack.acknowledgments.empty())
                SendFrame(*session, ack);

            for (auto& m : frame.messages)
            {
                HandleIncomingMessage(*session, std::move(m), toDispatch);
                if (session->closed)
                    break;
            }
        }

        const auto now = NowMs();
        std::vector<AddrKey> toErase;
        for (auto& [key, session] : g_mobile.byAddr)
        {
            if (session->closed)
            {
                toErase.push_back(key);
                continue;
            }
            if (now - session->lastReceive > 30000)
            {
                if (session->joinEmitted)
                    toDispatch.push_back({session->playerId, PACKET_ID_PLAYER_TIMEOUT, {}});
                session->closed = true;
                toErase.push_back(key);
                continue;
            }
            if (session->connected && now - session->lastPing >= 5000)
            {
                Bytes ping{0};
                AppendLE(ping, now, 8);
                SendReliableMessage(*session, ping.data(), ping.size(), ping.size() * 8, 0, 0);
                session->lastPing = now;
            }
            for (auto& [num, entry] : session->pending)
            {
                (void)num;
                if (now - entry.sent >= 300)
                {
                    entry.sent = now;
                    ReliableFrame f;
                    f.remoteTime = now;
                    f.messages.push_back(entry.message);
                    SendFrame(*session, f);
                }
            }
        }
        for (const auto& key : toErase)
        {
            auto it = g_mobile.byAddr.find(key);
            if (it != g_mobile.byAddr.end())
            {
                g_mobile.bySyntheticAddr.erase(it->second->playerId.GetBinaryAddress());
                g_mobile.byAddr.erase(it);
            }
        }
    }

    // Dispatch outside g_mobile.mutex so packet handlers can call SendPacket / Kick freely
    for (auto& pkt : toDispatch)
    {
        NetBitStreamInterface* pBs = g_pRealNetServer->AllocateNetServerBitStream(
            0x0030,
            pkt.payload.empty() ? nullptr : pkt.payload.data(),
            static_cast<uint>(pkt.payload.size()),
            true);
        if (pBs)
        {
            SNetExtraInfo* pExtra = new SNetExtraInfo();
            pExtra->m_bHasPing = true;
            pExtra->m_uiPing = pkt.ping;
            CGame::StaticProcessPacket(pkt.ucPacketId, pkt.playerId, pBs, pExtra);
            pExtra->Release();
            g_pRealNetServer->DeallocateNetServerBitStream(pBs);
        }
    }
}

bool CMobileNetServer::IsValidSocket(const NetServerPlayerID& playerID)
{
    std::lock_guard<std::mutex> lock(g_mobile.mutex);
    auto it = g_mobile.bySyntheticAddr.find(playerID.GetBinaryAddress());
    return it != g_mobile.bySyntheticAddr.end() && !it->second->closed;
}

bool CMobileNetServer::SendPacket(unsigned char ucPacketID, const NetServerPlayerID& playerID, NetBitStreamInterface* pBitStream,
                                  bool bBroadcast, NetServerPacketPriority /*packetPriority*/, NetServerPacketReliability packetReliability)
{
    std::lock_guard<std::mutex> lock(g_mobile.mutex);
    if (!g_mobile.running)
        return false;

    const std::uint8_t wireId = static_cast<std::uint8_t>(99 + ucPacketID);
    const std::uint8_t rel = static_cast<std::uint8_t>(packetReliability);

    Bytes wireBuf;
    const int bodyBytes = pBitStream ? pBitStream->GetNumberOfBytesUsed() : 0;
    const int bodyBits = pBitStream ? pBitStream->GetNumberOfBitsUsed() : 0;
    wireBuf.reserve(1 + static_cast<std::size_t>(bodyBytes));
    wireBuf.push_back(wireId);
    if (pBitStream && bodyBytes > 0 && pBitStream->GetData())
    {
        const unsigned char* raw = pBitStream->GetData();
        wireBuf.insert(wireBuf.end(), raw, raw + bodyBytes);
    }
    const std::size_t totalBits = 8 + static_cast<std::size_t>(bodyBits > 0 ? bodyBits : bodyBytes * 8);

    if (bBroadcast)
    {
        for (auto& [id, session] : g_mobile.bySyntheticAddr)
        {
            (void)id;
            if (session->connected && !session->closed)
                SendReliableMessage(*session, wireBuf.data(), wireBuf.size(), totalBits, rel, 0);
        }
        return true;
    }

    auto it = g_mobile.bySyntheticAddr.find(playerID.GetBinaryAddress());
    if (it == g_mobile.bySyntheticAddr.end() || it->second->closed)
        return false;
    return SendReliableMessage(*it->second, wireBuf.data(), wireBuf.size(), totalBits, rel, 0);
}

void CMobileNetServer::Kick(const NetServerPlayerID& playerID)
{
    std::lock_guard<std::mutex> lock(g_mobile.mutex);
    auto it = g_mobile.bySyntheticAddr.find(playerID.GetBinaryAddress());
    if (it == g_mobile.bySyntheticAddr.end())
        return;
    auto session = it->second;
    if (!session->closed && session->cipher)
    {
        Bytes bye{19};
        SendReliableMessage(*session, bye.data(), bye.size(), 8, 3, 0);
    }
    session->closed = true;
}

void CMobileNetServer::GetPlayerIP(const NetServerPlayerID& playerID, char strIP[22], unsigned short* usPort)
{
    std::lock_guard<std::mutex> lock(g_mobile.mutex);
    auto it = g_mobile.bySyntheticAddr.find(playerID.GetBinaryAddress());
    if (it == g_mobile.bySyntheticAddr.end())
    {
        snprintf(strIP, 22, "0.0.0.0");
        if (usPort)
            *usPort = 0;
        return;
    }
    snprintf(strIP, 22, "%s", it->second->ipStr.c_str());
    if (usPort)
        *usPort = it->second->portHost;
}

void CMobileNetServer::GetClientSerialAndVersion(const NetServerPlayerID& playerID, SFixedString<32>& strSerial, SFixedString<64>& strExtra,
                                                 SFixedString<32>& strVersion)
{
    char ip[22] = "0.0.0.0";
    GetPlayerIP(playerID, ip, nullptr);
    SString strSeed("GENESIS-MOBILE-%s-%u", ip, static_cast<unsigned int>(playerID.GetBinaryAddress()));
    MD5     md5;
    CMD5Hasher hasher;
    hasher.Calculate(strSeed.c_str(), strSeed.length(), md5);
    char szHex[33] = {};
    for (int i = 0; i < 16; ++i)
        snprintf(szHex + i * 2, 3, "%02X", md5.data[i]);
    strSerial = szHex;
    strExtra = "Android-Neon";
    strVersion = "1.7.0-9.29999.0";
}

bool CMobileNetServer::GetNetworkStatistics(NetStatistics* pDest, const NetServerPlayerID& playerID)
{
    if (!pDest)
        return false;
    std::memset(pDest, 0, sizeof(*pDest));
    std::lock_guard<std::mutex> lock(g_mobile.mutex);
    auto it = g_mobile.bySyntheticAddr.find(playerID.GetBinaryAddress());
    if (it == g_mobile.bySyntheticAddr.end())
        return false;
    pDest->bytesSent = it->second->bytesSent;
    pDest->bytesReceived = it->second->bytesReceived;
    pDest->packetsSent = it->second->packetsSent;
    pDest->packetsReceived = it->second->packetsReceived;
    pDest->messagesInResendBuffer = static_cast<unsigned int>(it->second->pending.size());
    return true;
}
