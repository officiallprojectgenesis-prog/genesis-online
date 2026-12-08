// ============================================================================
// Project Genesis — Client Hardening, Token Handshake & Integrity Guard
// ============================================================================
#pragma once

#ifdef _WIN32
#include <Windows.h>
#include <algorithm>
#include <cstdint>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <string>
#include <unordered_set>
#include <vector>

namespace GenesisAC
{
    inline std::string ToLowerAscii(std::string s)
    {
        for (char& c : s)
        {
            if (c >= 'A' && c <= 'Z')
                c = static_cast<char>(c + 32);
        }
        return s;
    }

    inline std::wstring ToLowerWide(std::wstring s)
    {
        for (wchar_t& c : s)
        {
            if (c >= L'A' && c <= L'Z')
                c = static_cast<wchar_t>(c + 32);
        }
        return s;
    }

    inline std::string DeriveTokenSalt()
    {
        static constexpr uint8_t MASKED[32] = {
            0x1d, 0x34, 0x09, 0x63, 0x31, 0x0a, 0x6e, 0x2c,
            0x08, 0x6d, 0x37, 0x02, 0x68, 0x2b, 0x16, 0x62,
            0x2d, 0x00, 0x6f, 0x39, 0x0e, 0x6b, 0x34, 0x18,
            0x6c, 0x22, 0x03, 0x69, 0x30, 0x12, 0x6a, 0x17
        };
        volatile uint8_t key = 0x5A;
        std::string      out(32, '\0');
        for (size_t i = 0; i < 32; ++i)
            out[i] = static_cast<char>(MASKED[i] ^ key);
        return out;
    }

    inline bool VerifyLauncherToken(const char* szCmdLine) noexcept
    {
        const char* cmd = szCmdLine ? szCmdLine : GetCommandLineA();
        if (!cmd)
            return false;

        const char* pTok = std::strstr(cmd, "--token=");
        if (!pTok)
            return false;

        pTok += 8;
        std::string provided;
        while (*pTok && *pTok != ' ' && *pTok != '\t' && *pTok != '"')
        {
            provided.push_back(*pTok++);
        }
        if (provided.size() != 64)
            return false;
        provided = ToLowerAscii(std::move(provided));

        const std::string salt = DeriveTokenSalt();
        const int64_t     utcMin = static_cast<int64_t>(std::time(nullptr)) / 60;
        for (int64_t delta = -1; delta <= 1; ++delta)
        {
            const SString     material("%lld:%s", static_cast<long long>(utcMin + delta), salt.c_str());
            const std::string expected = ToLowerAscii(SharedUtil::GenerateSha256HexString(material));
            if (provided == expected)
                return true;
        }
        return false;
    }

    inline void HideCurrentThreadFromDebugger() noexcept
    {
        using FnNtSetInformationThread = LONG(NTAPI*)(HANDLE, ULONG, PVOID, ULONG);
        HMODULE hNtDll = GetModuleHandleW(L"ntdll.dll");
        if (!hNtDll)
            return;
        auto pNtSetInfo = reinterpret_cast<FnNtSetInformationThread>(GetProcAddress(hNtDll, "NtSetInformationThread"));
        if (pNtSetInfo)
        {
            constexpr ULONG THREAD_HIDE_FROM_DEBUGGER = 0x11;
            pNtSetInfo(GetCurrentThread(), THREAD_HIDE_FROM_DEBUGGER, nullptr, 0);
        }
    }

    inline bool IsForbiddenExtension(const std::string& extLower)
    {
        return extLower == ".asi" || extLower == ".cleo" || extLower == ".sf" || extLower == ".cs" || extLower == ".luac";
    }

    inline bool IsWhitelistedGtaRootDll(const std::string& nameLower)
    {
        return nameLower == "eax.dll" || nameLower == "ogg.dll" || nameLower == "vorbis.dll" || nameLower == "vorbisfile.dll";
    }

    inline bool IsWhitelistedClientDll(const std::string& nameLower)
    {
        static const std::unordered_set<std::string> s_allowed = {
            "client.dll",
            "lua5.1c.dll",
            "pcre2.dll",
            "bass.dll",
            "bassflac.dll",
            "bassmidi.dll",
            "bassmix.dll",
            "bassopus.dll",
            "basswebm.dll",
            "basswma.dll",
            "bass_aac.dll",
            "bass_ac3.dll",
            "bass_fx.dll",
            "cefweb.dll",
            "cgui.dll",
            "chrome_elf.dll",
            "core.dll",
            "d3dcompiler_42.dll",
            "d3dcompiler_43.dll",
            "d3dcompiler_47.dll",
            "d3dcompiler_47.maetro.dll",
            "d3dx9_42.dll",
            "d3dx9_43.dll",
            "game_sa.dll",
            "libcef.dll",
            "libegl.dll",
            "libglesv2.dll",
            "loader.dll",
            "mtasa.dll",
            "multiplayer_sa.dll",
            "netc.dll",
            "netc_d.dll",
            "pthread.dll",
            "tags.dll",
            "vk_swiftshader.dll",
            "vulkan-1.dll",
            "xinput1_3_mta.dll",
            "xinput9_1_0_mta.dll",
            "xmll.dll",
            "ceflauncher_dll.dll",
            "widevinecdm.dll",
            "msvcp140.dll",
            "vcruntime140.dll",
            "vcruntime140_1.dll",
            "ucrtbase.dll",
            "skygfx_mta.dll",
            "fmod.dll",
            "fmodstudio.dll",
            "fmod_distance_filter.dll",
            "fmod_gain.dll",
        };
        return s_allowed.find(nameLower) != s_allowed.end();
    }

    inline bool LoadSignedManifest(const SString& dir, const char* filename, std::unordered_map<std::string, std::string>& outHashes)
    {
        outHashes.clear();
        const SString manifestPath = PathJoin(dir, filename);
        SString       content;
        if (!SharedUtil::FileLoad(std::nothrow, manifestPath, content) || content.empty())
            return false;

        // Normalize CRLF -> LF
        std::string text = content;
        text.erase(std::remove(text.begin(), text.end(), '\r'), text.end());

        const size_t firstNl = text.find('\n');
        if (firstNl == std::string::npos || text.rfind("SIG=", 0) != 0)
            return false;

        const std::string sig = ToLowerAscii(text.substr(4, firstNl - 4));
        if (sig.size() != 64)
            return false;

        std::string body = text.substr(firstNl + 1);
        while (!body.empty() && body.back() == '\n')
            body.pop_back();

        const std::string salt = DeriveTokenSalt();
        const std::string verifyPayload = salt + "\n" + body + "\n" + salt;
        const std::string expectedSig = ToLowerAscii(SharedUtil::GenerateSha256HexString(SStringX(verifyPayload.data(), verifyPayload.size())));
        if (sig != expectedSig)
            return false;

        size_t pos = 0;
        while (pos < body.size())
        {
            const size_t nextNl = body.find('\n', pos);
            const size_t end = (nextNl == std::string::npos) ? body.size() : nextNl;
            const size_t eq = body.find('=', pos);
            if (eq != std::string::npos && eq < end)
            {
                std::string rel = ToLowerAscii(body.substr(pos, eq - pos));
                std::string hash = ToLowerAscii(body.substr(eq + 1, end - (eq + 1)));
                if (!rel.empty() && hash.size() == 64)
                    outHashes.emplace(std::move(rel), std::move(hash));
            }
            if (nextNl == std::string::npos)
                break;
            pos = nextNl + 1;
        }
        return !outHashes.empty();
    }

    inline void ScanGameDirectories(const SString& gtaDir, const SString& clientDir)
    {
        namespace fs = std::filesystem;
        std::error_code ec;

        // 1. Scan clientDir against official DLL whitelist + launcher-signed SHA-256 manifest (blocks Proxy DLLs)
        if (!clientDir.empty())
        {
            std::unordered_map<std::string, std::string> clientManifest;
            if (!LoadSignedManifest(clientDir, "genesis-client.manifest", clientManifest))
            {
                WriteDebugEvent("GenesisAC: Missing or invalid signed client manifest (genesis-client.manifest)");
                TerminateProcess(GetCurrentProcess(), 0);
                return;
            }

            const fs::path clientRoot = fs::weakly_canonical(fs::path(FromUTF8(clientDir)), ec);
            for (fs::recursive_directory_iterator it(clientRoot, fs::directory_options::skip_permission_denied, ec), end; it != end; it.increment(ec))
            {
                if (ec)
                    continue;
                const fs::path    rel = it->path().lexically_relative(clientRoot);
                const std::string relLower = ToLowerAscii(rel.generic_string());
                if (it->is_directory(ec))
                {
                    if (relLower == "mods/deathmatch/resources")
                    {
                        // Auto-clean any manually dropped non-hashed resource folders/files
                        std::error_code        resEc;
                        std::vector<fs::path>  foreignEntries;
                        for (fs::directory_iterator rIt(it->path(), fs::directory_options::skip_permission_denied, resEc), rEnd; rIt != rEnd;
                             rIt.increment(resEc))
                        {
                            if (resEc)
                                continue;
                            const std::string entryName = ToLowerAscii(rIt->path().filename().string());
                            if (!rIt->is_directory(resEc) || entryName.rfind("r_", 0) != 0 || entryName.size() != 18)
                                foreignEntries.push_back(rIt->path());
                        }
                        for (const auto& foreignPath : foreignEntries)
                        {
                            std::error_code delEc;
                            fs::remove_all(foreignPath, delEc);
                            WriteDebugEvent(SString("GenesisAC: Auto-cleaned foreign resource entry: %s", foreignPath.filename().string().c_str()));
                        }
                        it.disable_recursion_pending();
                    }
                    else if (relLower == "mods/deathmatch/cache" || relLower == "mods/deathmatch/priv" || relLower == "mta/cache" ||
                             relLower == "mta/cef/cache" || relLower == "mta/logs" || relLower == "mta/dumps" || relLower == "screenshots")
                    {
                        it.disable_recursion_pending();
                    }
                    continue;
                }
                if (relLower == "genesis-client.manifest")
                    continue;

                const std::string extLower = ToLowerAscii(it->path().extension().string());
                if (IsForbiddenExtension(extLower))
                {
                    std::error_code delEc;
                    if (fs::remove(it->path(), delEc) && !delEc)
                    {
                        WriteDebugEvent(SString("GenesisAC: Auto-cleaned forbidden file in client: %s", relLower.c_str()));
                        continue;
                    }
                    WriteDebugEvent(SString("GenesisAC: Blocked forbidden file in client: %s", relLower.c_str()));
                    TerminateProcess(GetCurrentProcess(), 0);
                    return;
                }
                if (extLower == ".dll" || extLower == ".exe")
                {
                    auto mIt = clientManifest.find(relLower);
                    if (mIt == clientManifest.end())
                    {
                        std::error_code delEc;
                        if (fs::remove(it->path(), delEc) && !delEc)
                        {
                            WriteDebugEvent(SString("GenesisAC: Auto-cleaned unmanifested client binary: %s", relLower.c_str()));
                            continue;
                        }
                        WriteDebugEvent(SString("GenesisAC: Blocked unmanifested client binary: %s", relLower.c_str()));
                        TerminateProcess(GetCurrentProcess(), 0);
                        return;
                    }

                    const std::string actualHash = ToLowerAscii(SharedUtil::GenerateSha256HexStringFromFile(SStringX(it->path().string().c_str())));
                    if (actualHash != mIt->second)
                    {
                        WriteDebugEvent(SString("GenesisAC: Client binary hash mismatch (Proxy DLL / tamper): %s", relLower.c_str()));
                        TerminateProcess(GetCurrentProcess(), 0);
                        return;
                    }
                }
            }
        }

        // 2. Scan gtaDir against the launcher-signed dynamic manifest (allows any official bin.zip mod/asi/dll)
        if (!gtaDir.empty())
        {
            std::unordered_map<std::string, std::string> gtaManifest;
            if (!LoadSignedManifest(gtaDir, "genesis-gta.manifest", gtaManifest))
            {
                WriteDebugEvent("GenesisAC: Missing or invalid signed GTA manifest (genesis-gta.manifest)");
                TerminateProcess(GetCurrentProcess(), 0);
                return;
            }

            const fs::path gtaRoot = fs::weakly_canonical(fs::path(FromUTF8(gtaDir)), ec);
            for (fs::recursive_directory_iterator it(gtaRoot, fs::directory_options::skip_permission_denied, ec), end; it != end; it.increment(ec))
            {
                if (ec)
                    continue;
                const fs::path    rel = it->path().lexically_relative(gtaRoot);
                const std::string relLower = ToLowerAscii(rel.generic_string());
                if (it->is_directory(ec))
                {
                    if (relLower == "client")
                        it.disable_recursion_pending();
                    continue;
                }
                if (relLower == "genesis-gta.manifest")
                    continue;

                const std::string extLower = ToLowerAscii(it->path().extension().string());
                const bool        bCheckHash = IsForbiddenExtension(extLower) || extLower == ".dll" ||
                                        relLower == "data/handling.cfg" || relLower == "data/weapon.dat";
                if (!bCheckHash)
                    continue;

                auto mIt = gtaManifest.find(relLower);
                if (mIt == gtaManifest.end())
                {
                    std::error_code delEc;
                    if (fs::remove(it->path(), delEc) && !delEc)
                    {
                        WriteDebugEvent(SString("GenesisAC: Auto-cleaned unmanifested GTA file: %s", relLower.c_str()));
                        continue;
                    }
                    WriteDebugEvent(SString("GenesisAC: Blocked unmanifested GTA file: %s", relLower.c_str()));
                    TerminateProcess(GetCurrentProcess(), 0);
                    return;
                }

                const std::string actualHash = ToLowerAscii(SharedUtil::GenerateSha256HexStringFromFile(SStringX(it->path().string().c_str())));
                if (actualHash != mIt->second)
                {
                    WriteDebugEvent(SString("GenesisAC: GTA file hash mismatch: %s", relLower.c_str()));
                    TerminateProcess(GetCurrentProcess(), 0);
                    return;
                }
            }
        }
    }

    inline void VerifyCriticalGameFiles(const SString&)
    {
        // Critical GTA file integrity (handling.cfg, weapon.dat, .asi, .dll) is verified dynamically
        // against the launcher-signed genesis-gta.manifest in ScanGameDirectories().
    }

    inline void CheckLoadedModules(const std::wstring& gtaDirLower, const std::wstring& clientDirLower) noexcept
    {
        using FnEnumProcessModules = BOOL(WINAPI*)(HANDLE, HMODULE*, DWORD, LPDWORD);
        using FnGetModuleFileNameExW = DWORD(WINAPI*)(HANDLE, HMODULE, LPWSTR, DWORD);

        HMODULE hK32 = GetModuleHandleW(L"kernel32.dll");
        if (!hK32)
            return;
        auto pEnumModules = reinterpret_cast<FnEnumProcessModules>(GetProcAddress(hK32, "K32EnumProcessModules"));
        auto pGetModName = reinterpret_cast<FnGetModuleFileNameExW>(GetProcAddress(hK32, "K32GetModuleFileNameExW"));
        if (!pEnumModules || !pGetModName)
            return;

        HMODULE mods[512]{};
        DWORD   cbNeeded = 0;
        HANDLE  hProc = GetCurrentProcess();
        if (!pEnumModules(hProc, mods, sizeof(mods), &cbNeeded))
            return;

        const DWORD count = std::min<DWORD>(cbNeeded / sizeof(HMODULE), 512);
        wchar_t     pathBuf[MAX_PATH * 2]{};
        for (DWORD i = 0; i < count; ++i)
        {
            const DWORD len = pGetModName(hProc, mods[i], pathBuf, static_cast<DWORD>(std::size(pathBuf)));
            if (len == 0)
                continue;

            std::wstring p = ToLowerWide(std::wstring(pathBuf, len));
            std::replace(p.begin(), p.end(), L'/', L'\\');

            if (p.find(L"\\windows\\") != std::wstring::npos)
                continue;
            if (!clientDirLower.empty() && p.rfind(clientDirLower, 0) == 0)
                continue;
            if (!gtaDirLower.empty() && p.rfind(gtaDirLower, 0) == 0)
                continue;

            if (p.find(L"\\desktop\\") != std::wstring::npos || p.find(L"\\downloads\\") != std::wstring::npos ||
                p.find(L"\\appdata\\local\\temp\\") != std::wstring::npos || p.find(L"\\appdata\\roaming\\") != std::wstring::npos)
            {
                WriteDebugEvent(SStringX("GenesisAC: Blocked injected module from user path"));
                TerminateProcess(hProc, 0);
                return;
            }
        }
    }

    inline void PulseAntiDebug(const SString& gtaDir = "", const SString& clientDir = "") noexcept
    {
        static long long s_lastCheckMs = 0;
        const long long  nowMs = GetTickCount64_();
        if (nowMs - s_lastCheckMs < 5000LL)
            return;
        s_lastCheckMs = nowMs;

        if (IsDebuggerPresent())
        {
            TerminateProcess(GetCurrentProcess(), 0);
            return;
        }

        BOOL bRemoteDebugger = FALSE;
        if (CheckRemoteDebuggerPresent(GetCurrentProcess(), &bRemoteDebugger) && bRemoteDebugger)
        {
            TerminateProcess(GetCurrentProcess(), 0);
            return;
        }

        static std::wstring s_gtaLower = ToLowerWide(FromUTF8(gtaDir).c_str());
        static std::wstring s_clientLower = ToLowerWide(FromUTF8(clientDir).c_str());
        CheckLoadedModules(s_gtaLower, s_clientLower);
    }
}  // namespace GenesisAC
#endif
