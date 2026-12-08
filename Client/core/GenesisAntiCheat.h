// ============================================================================
// Project Genesis — Lightweight Anti-Debug & Process Hardening
// ============================================================================
#pragma once

#ifdef _WIN32
#include <Windows.h>
#include <cstdint>

namespace GenesisAC
{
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

    inline void PulseAntiDebug() noexcept
    {
        static ULONGLONG s_lastCheckMs = 0;
        const ULONGLONG  nowMs = GetTickCount64();
        if (nowMs - s_lastCheckMs < 5000ULL)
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
        }
    }
}  // namespace GenesisAC
#endif
