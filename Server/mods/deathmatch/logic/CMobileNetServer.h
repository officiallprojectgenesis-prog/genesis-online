// [PROJECT: GENESIS] Open-source UDP transport server for Genesis-Android (MTA Neon 0x0030)
#pragma once

#include <net/CNetServer.h>
#include <cstdint>

class CMobileNetServer
{
public:
    static bool Start(unsigned short usPort = 30123);
    static void Stop();
    static void DoPulse();
    static bool IsRunning();

    static bool IsMobileSocket(const NetServerPlayerID& playerID)
    {
        return (playerID.GetBinaryAddress() & 0xFF000000u) == 0xFE000000u;
    }

    static bool IsValidSocket(const NetServerPlayerID& playerID);
    static bool SendPacket(unsigned char ucPacketID, const NetServerPlayerID& playerID, NetBitStreamInterface* pBitStream,
                           bool bBroadcast, NetServerPacketPriority packetPriority, NetServerPacketReliability packetReliability);
    static void Kick(const NetServerPlayerID& playerID);
    static void GetPlayerIP(const NetServerPlayerID& playerID, char strIP[22], unsigned short* usPort);
    static void GetClientSerialAndVersion(const NetServerPlayerID& playerID, SFixedString<32>& strSerial, SFixedString<64>& strExtra,
                                          SFixedString<32>& strVersion);
    static bool GetNetworkStatistics(NetStatistics* pDest, const NetServerPlayerID& playerID);
};
