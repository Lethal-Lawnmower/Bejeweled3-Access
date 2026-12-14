#pragma once
// Makes RtlUnwind behave under Wine as it does on Windows, for tests.
//
// On 32-bit Windows, RtlUnwind comes back with EBX, ESI and EDI cleared; Wine keeps them.
// Code that relies on them works on Linux and crashes on Windows. Call this first, and
// every later RtlUnwind from this file clears them too.

#include <windows.h>

extern "C" void* g_realRtlUnwind;
void* g_realRtlUnwind = nullptr;
extern "C" void* _imp__RtlUnwind_slot __asm__("__imp__RtlUnwind@16");

extern "C" __declspec(naked) void ClearingRtlUnwind() {
    __asm {
        push dword ptr [esp + 16]
        push dword ptr [esp + 16]
        push dword ptr [esp + 16]
        push dword ptr [esp + 16]
        call dword ptr [g_realRtlUnwind]
        xor ebx, ebx
        xor esi, esi
        xor edi, edi
        ret 16
    }
}

inline void UnwindLikeWindows() {
    DWORD old;
    g_realRtlUnwind = _imp__RtlUnwind_slot;
    VirtualProtect(&_imp__RtlUnwind_slot, 4, PAGE_READWRITE, &old);
    _imp__RtlUnwind_slot = reinterpret_cast<void*>(&ClearingRtlUnwind);
}
