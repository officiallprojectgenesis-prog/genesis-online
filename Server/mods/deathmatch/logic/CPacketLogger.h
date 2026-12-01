/*****************************************************************************
 *
 *  PROJECT:     Project : Genesis
 *  FILE:        mods/deathmatch/logic/CPacketLogger.h
 *  PURPOSE:     Thread-safe toggleable network packet logger (logs/packets.log)
 *
 *****************************************************************************/

#pragma once

#include <atomic>
#include <mutex>
#include <string>

struct NetServerPlayerID;
class NetBitStreamInterface;

class CPacketLogger
{
public:
    static void SetEnabled(bool bEnabled);
    static bool IsEnabled();

    static void SetFilterPacketId(int iPacketId);
    static int  GetFilterPacketId();

    static const char* GetPacketName(unsigned char ucPacketID);

    static void LogPacket(const char* szDirection, unsigned char ucPacketID, const NetServerPlayerID& socket, NetBitStreamInterface* pBitStream,
                          bool bUnhandled = false);

private:
    static std::atomic<bool> ms_bEnabled;
    static std::atomic<int>  ms_iFilterPacketId;
    static std::mutex        ms_Mutex;
};
