/*****************************************************************************
 *
 *  PROJECT:     Project : Genesis
 *  FILE:        mods/deathmatch/logic/CPacketLogger.cpp
 *  PURPOSE:     Thread-safe toggleable network packet logger (logs/packets.log)
 *
 *****************************************************************************/

#include "StdInc.h"
#include "CPacketLogger.h"
#include "CMobileNetServer.h"
#include "CGame.h"
#include "CPlayerManager.h"
#include "CPlayer.h"
#include <chrono>
#include <ctime>
#include <fstream>
#include <iomanip>
#include <sstream>

extern CGame* g_pGame;

std::atomic<bool> CPacketLogger::ms_bEnabled{false};
std::atomic<int>  CPacketLogger::ms_iFilterPacketId{-1};
std::mutex        CPacketLogger::ms_Mutex;

void CPacketLogger::SetEnabled(bool bEnabled)
{
    ms_bEnabled.store(bEnabled, std::memory_order_relaxed);
}

bool CPacketLogger::IsEnabled()
{
    return ms_bEnabled.load(std::memory_order_relaxed);
}

void CPacketLogger::SetFilterPacketId(int iPacketId)
{
    ms_iFilterPacketId.store(iPacketId, std::memory_order_relaxed);
}

int CPacketLogger::GetFilterPacketId()
{
    return ms_iFilterPacketId.load(std::memory_order_relaxed);
}

const char* CPacketLogger::GetPacketName(unsigned char ucPacketID)
{
    switch (ucPacketID)
    {
        case PACKET_ID_PLAYER_JOIN:
            return "PACKET_ID_PLAYER_JOIN";
        case PACKET_ID_PLAYER_JOINDATA:
            return "PACKET_ID_PLAYER_JOINDATA";
        case PACKET_ID_PLAYER_QUIT:
            return "PACKET_ID_PLAYER_QUIT";
        case PACKET_ID_PLAYER_TIMEOUT:
            return "PACKET_ID_PLAYER_TIMEOUT";
        case PACKET_ID_MOD_NAME:
            return "PACKET_ID_MOD_NAME";
        case PACKET_ID_PACKET_PROGRESS:
            return "PACKET_ID_PACKET_PROGRESS";
        case PACKET_ID_MTA_RESERVED_03:
            return "PACKET_ID_MTA_RESERVED_03";
        case PACKET_ID_PLAYER_PURESYNC:
            return "PACKET_ID_PLAYER_PURESYNC";
        case PACKET_ID_PLAYER_VEHICLE_PURESYNC:
            return "PACKET_ID_PLAYER_VEHICLE_PURESYNC";
        case PACKET_ID_PLAYER_KEYSYNC:
            return "PACKET_ID_PLAYER_KEYSYNC";
        case PACKET_ID_PLAYER_BULLETSYNC:
            return "PACKET_ID_PLAYER_BULLETSYNC";
        case PACKET_ID_PED_TASK:
            return "PACKET_ID_PED_TASK";
        case PACKET_ID_PLAYER_NO_SOCKET:
            return "PACKET_ID_PLAYER_NO_SOCKET";
        case PACKET_ID_PLAYER_ACINFO:
            return "PACKET_ID_PLAYER_ACINFO";
        case PACKET_ID_PLAYER_DIAGNOSTIC:
            return "PACKET_ID_PLAYER_DIAGNOSTIC";
        case PACKET_ID_PLAYER_SCREENSHOT:
            return "PACKET_ID_PLAYER_SCREENSHOT";
        case PACKET_ID_PLAYER_TRANSGRESSION:
            return "PACKET_ID_PLAYER_TRANSGRESSION";
        case PACKET_ID_RPC:
            return "PACKET_ID_RPC";
        case PACKET_ID_LUA:
            return "PACKET_ID_LUA";
        case PACKET_ID_LUA_ELEMENT_RPC:
            return "PACKET_ID_LUA_ELEMENT_RPC";
        case PACKET_ID_LATENT_TRANSFER:
            return "PACKET_ID_LATENT_TRANSFER";
        case PACKET_ID_ENTITY_ADD:
            return "PACKET_ID_ENTITY_ADD";
        case PACKET_ID_ENTITY_REMOVE:
            return "PACKET_ID_ENTITY_REMOVE";
        case PACKET_ID_CHAT_ECHO:
            return "PACKET_ID_CHAT_ECHO";
        case PACKET_ID_CONSOLE_ECHO:
            return "PACKET_ID_CONSOLE_ECHO";
        case PACKET_ID_PED_SYNC:
            return "PACKET_ID_PED_SYNC";
        case PACKET_ID_PED_WASTED:
            return "PACKET_ID_PED_WASTED";
        case PACKET_ID_PLAYER_WASTED:
            return "PACKET_ID_PLAYER_WASTED";
        case PACKET_ID_PLAYER_LIST:
            return "PACKET_ID_PLAYER_LIST";
        case PACKET_ID_PLAYER_SPAWN:
            return "PACKET_ID_PLAYER_SPAWN";
        case PACKET_ID_RESOURCE_START:
            return "PACKET_ID_RESOURCE_START";
        case PACKET_ID_RESOURCE_STOP:
            return "PACKET_ID_RESOURCE_STOP";
        case PACKET_ID_DETONATE_SATCHELS:
            return "PACKET_ID_DETONATE_SATCHELS";
        case PACKET_ID_EXPLOSION:
            return "PACKET_ID_EXPLOSION";
        case PACKET_ID_FIRE:
            return "PACKET_ID_FIRE";
        case PACKET_ID_PROJECTILE:
            return "PACKET_ID_PROJECTILE";
        default:
            return "PACKET_ID_UNKNOWN";
    }
}

void CPacketLogger::LogPacket(const char* szDirection, unsigned char ucPacketID, const NetServerPlayerID& socket, NetBitStreamInterface* pBitStream,
                              bool bUnhandled)
{
    if (!IsEnabled())
        return;

    const int iFilter = GetFilterPacketId();
    if (iFilter >= 0 && static_cast<int>(ucPacketID) != iFilter)
        return;

    // Resolve player info before acquiring file lock
    std::string strPlayerTag = "UNASSIGNED";
    std::string strClientType = CMobileNetServer::IsMobileSocket(socket) ? "[MOBILE]" : "[PC]";
    if (g_pGame && g_pGame->GetPlayerManager())
    {
        CPlayer* pPlayer = g_pGame->GetPlayerManager()->Get(socket);
        if (pPlayer)
        {
            strPlayerTag = SString("ID:%u (%s)", pPlayer->GetID().Value(), pPlayer->GetNick());
            if (pPlayer->IsMobileClient())
                strClientType = "[MOBILE]";
        }
    }

    int         iBits = 0;
    int         iBytes = 0;
    std::string strHexSummary;
    if (pBitStream)
    {
        iBits = pBitStream->GetNumberOfBitsUsed();
        iBytes = pBitStream->GetNumberOfBytesUsed();

        if (bUnhandled && iBytes > 0)
        {
            const int     iSavedReadOffset = pBitStream->GetReadOffsetAsBits();
            pBitStream->ResetReadPointer();
            const int     iPreviewBytes = std::min(iBytes, 32);
            unsigned char buf[32]{};
            if (pBitStream->ReadBits(reinterpret_cast<char*>(buf), iPreviewBytes * 8))
            {
                std::ostringstream hexStream;
                hexStream << std::hex << std::uppercase << std::setfill('0');
                for (int i = 0; i < iPreviewBytes; ++i)
                {
                    if (i > 0)
                        hexStream << ' ';
                    hexStream << std::setw(2) << static_cast<unsigned int>(buf[i]);
                }
                if (iBytes > iPreviewBytes)
                    hexStream << " ...";
                strHexSummary = hexStream.str();
            }
            pBitStream->SetReadOffsetAsBits(iSavedReadOffset);
        }
    }

    // Format timestamp
    const auto now = std::chrono::system_clock::now();
    const auto nowTimeT = std::chrono::system_clock::to_time_t(now);
    const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(now.time_since_epoch()) % 1000;
    std::tm    tmBuf{};
#ifdef _WIN32
    localtime_s(&tmBuf, &nowTimeT);
#else
    localtime_r(&nowTimeT, &tmBuf);
#endif

    char szTime[32]{};
    std::snprintf(szTime, sizeof(szTime), "%04d-%02d-%02d %02d:%02d:%02d.%03d", tmBuf.tm_year + 1900, tmBuf.tm_mon + 1, tmBuf.tm_mday, tmBuf.tm_hour,
                  tmBuf.tm_min, tmBuf.tm_sec, static_cast<int>(ms.count()));

    std::lock_guard<std::mutex> lock(ms_Mutex);
    const SString               strLogPath = PathJoin(g_pServerInterface->GetModManager()->GetServerPath(), "logs", "packets.log");
    MakeSureDirExists(strLogPath);

    std::ofstream out(strLogPath, std::ios::app);
    if (!out.is_open())
        return;

    out << "[" << szTime << "] [" << (szDirection ? szDirection : "?") << "] " << strClientType << " [" << strPlayerTag << "] Packet="
        << static_cast<unsigned int>(ucPacketID) << " (" << GetPacketName(ucPacketID) << ") Bits=" << iBits << " Bytes=" << iBytes;
    if (bUnhandled)
    {
        out << " [UNHANDLED]";
        if (!strHexSummary.empty())
            out << " Hex=[" << strHexSummary << "]";
    }
    out << "\n";
}
